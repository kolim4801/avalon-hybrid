with Interfaces; use Interfaces;
with System.Storage_Elements;
with SoA.Arenas;

package body SoA.Pathfinding is
   use System;
   use System.Storage_Elements;

   type Node_I16_Arr is array (0 .. Max_Nodes - 1) of I16;
   type Node_I32_Arr is array (0 .. Max_Nodes - 1) of I32;
   type Node_U8_Arr  is array (0 .. Max_Nodes - 1) of U8;

   type Path_Workspace is record
      Open_X      : Node_I16_Arr;
      Open_Y      : Node_I16_Arr;
      G_Score     : Node_I32_Arr;
      F_Score     : Node_I32_Arr;
      Parent_Idx  : Node_I16_Arr;
      State       : Node_U8_Arr;
   end record;

   function Is_Walkable
     (X, Y      : I16;
      Map_W     : U16;
      Map_H     : U16;
      Col_Addr  : System.Address;
      Col_Bytes : U64;
      Door_Clears : Door_Clear_Arr := Empty_Door_Clears) return Boolean
   is
      Idx : U64;
   begin
      if X < 0 or else Y < 0 or else X >= I16 (Map_W) or else Y >= I16 (Map_H) then
         return False;
      end if;
      if Col_Addr = System.Null_Address or else Col_Bytes = 0 then
         return True;
      end if;
      Idx := U64 (Y) * U64 (Map_W) + U64 (X);
      if Idx >= Col_Bytes then
         return True;
      end if;
      declare
         Col_Map : Storage_Array (0 .. Storage_Offset (Col_Bytes - 1))
           with Address => Col_Addr, Import => True;
      begin
         if Col_Map (Storage_Offset (Idx)) = 0 then
            return True;
         end if;
         for C of Door_Clears loop
            if C.Valid and then X >= C.X0 and then X <= C.X1
              and then Y >= C.Y0 and then Y <= C.Y1
            then
               return True;
            end if;
         end loop;
         return False;
      end;
   end Is_Walkable;

   function Heuristic (X1, Y1, X2, Y2 : I16) return I32 is
      DX : constant I32 := abs (I32 (X1) - I32 (X2));
      DY : constant I32 := abs (I32 (Y1) - I32 (Y2));
   begin
      return 10 * (DX + DY) - 6 * I32'Min (DX, DY);
   end Heuristic;

   procedure Find_Path
     (Start_X   : I16;
      Start_Y   : I16;
      Goal_X    : I16;
      Goal_Y    : I16;
      Map_W     : U16;
      Map_H     : U16;
      Col_Addr  : System.Address;
      Col_Bytes : U64;
      Out_Path  : out Path_Result) is
   begin
      Find_Path (Start_X, Start_Y, Goal_X, Goal_Y, Map_W, Map_H,
                 Col_Addr, Col_Bytes, Empty_Door_Clears, Out_Path);
   end Find_Path;

   procedure Find_Path
     (Start_X   : I16;
      Start_Y   : I16;
      Goal_X    : I16;
      Goal_Y    : I16;
      Map_W     : U16;
      Map_H     : U16;
      Col_Addr  : System.Address;
      Col_Bytes : U64;
      Door_Clears : Door_Clear_Arr;
      Out_Path  : out Path_Result)
   is
      Work_Addr : constant System.Address :=
        SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Path_Off);
      Local_Work : Path_Workspace;
      DX_Arr : constant array (0 .. 7) of I16 := (1, -1, 0, 0, 1, 1, -1, -1);
      DY_Arr : constant array (0 .. 7) of I16 := (0, 0, 1, -1, 1, -1, 1, -1);

      procedure Run_On_Work (W : in out Path_Workspace) is
         Node_Count : Natural := 1;
         Best_Idx   : Integer;
         Best_F     : I32;
         NX, NY     : I16;
         Found_Slot : Integer;
         Goal_Node  : Integer := -1;
         Cur        : Integer;
         Rev_X      : Waypoint_Coords := (others => 0);
         Rev_Y      : Waypoint_Coords := (others => 0);
         Rev_N      : Natural := 0;
         Step_Cost  : I32;
      begin
         W.State := (others => 0);
         W.Open_X (0) := Start_X;
         W.Open_Y (0) := Start_Y;
         W.G_Score (0) := 0;
         W.F_Score (0) := Heuristic (Start_X, Start_Y, Goal_X, Goal_Y);
         W.Parent_Idx (0) := -1;
         W.State (0) := 1;

         for Iter in 1 .. Max_Nodes loop
            pragma Unreferenced (Iter);
            Best_Idx := -1;
            Best_F := I32'Last;
            for I in 0 .. Node_Count - 1 loop
               if W.State (I) = 1 and then W.F_Score (I) < Best_F then
                  Best_F := W.F_Score (I);
                  Best_Idx := I;
               end if;
            end loop;
            exit when Best_Idx < 0;

            if W.Open_X (Best_Idx) = Goal_X and then W.Open_Y (Best_Idx) = Goal_Y then
               Goal_Node := Best_Idx;
               exit;
            end if;
            W.State (Best_Idx) := 2;

            for Dir in 0 .. 7 loop
               Step_Cost := (if Dir < 4 then 10 else 14);
               NX := W.Open_X (Best_Idx) + DX_Arr (Dir);
               NY := W.Open_Y (Best_Idx) + DY_Arr (Dir);
               if Is_Walkable (NX, NY, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
                 and then (Dir < 4 or else
                   (Is_Walkable (NX, W.Open_Y (Best_Idx), Map_W, Map_H,
                                 Col_Addr, Col_Bytes, Door_Clears)
                    and then Is_Walkable (W.Open_X (Best_Idx), NY, Map_W, Map_H,
                                          Col_Addr, Col_Bytes, Door_Clears)))
               then
                  Found_Slot := -1;
                  for J in 0 .. Node_Count - 1 loop
                     if W.Open_X (J) = NX and then W.Open_Y (J) = NY then
                        Found_Slot := J;
                        exit;
                     end if;
                  end loop;
                  if Found_Slot >= 0 then
                     if W.State (Found_Slot) = 1 and then
                        W.G_Score (Best_Idx) + Step_Cost < W.G_Score (Found_Slot)
                     then
                        W.G_Score (Found_Slot) := W.G_Score (Best_Idx) + Step_Cost;
                        W.F_Score (Found_Slot) := W.G_Score (Found_Slot) +
                          Heuristic (NX, NY, Goal_X, Goal_Y);
                        W.Parent_Idx (Found_Slot) := I16 (Best_Idx);
                     end if;
                  elsif Node_Count < Max_Nodes then
                     W.Open_X (Node_Count) := NX;
                     W.Open_Y (Node_Count) := NY;
                     W.G_Score (Node_Count) := W.G_Score (Best_Idx) + Step_Cost;
                     W.F_Score (Node_Count) := W.G_Score (Node_Count) +
                       Heuristic (NX, NY, Goal_X, Goal_Y);
                     W.Parent_Idx (Node_Count) := I16 (Best_Idx);
                     W.State (Node_Count) := 1;
                     Node_Count := Node_Count + 1;
                  end if;
               end if;
            end loop;
         end loop;

         if Goal_Node >= 0 then
            Cur := Goal_Node;
            while Cur >= 0 and then Rev_N < Max_Waypoints loop
               Rev_X (Rev_N) := W.Open_X (Cur);
               Rev_Y (Rev_N) := W.Open_Y (Cur);
               Rev_N := Rev_N + 1;
               Cur := Integer (W.Parent_Idx (Cur));
            end loop;
            --  Never expose a suffix whose first waypoint skips the start.
            if Cur >= 0 then return; end if;
            Out_Path.Count := U16 (Rev_N);
            Out_Path.Found := True;
            for K in 0 .. Rev_N - 1 loop
               Out_Path.X (K) := Rev_X (Rev_N - 1 - K);
               Out_Path.Y (K) := Rev_Y (Rev_N - 1 - K);
            end loop;
         end if;
      end Run_On_Work;
   begin
      Out_Path := (Count => 0, X => (others => 0), Y => (others => 0), Found => False);
      if Map_W = 0 or else Map_H = 0
        or else not Is_Walkable (Start_X, Start_Y, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
        or else not Is_Walkable (Goal_X, Goal_Y, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
      then
         return;
      end if;

      if Start_X = Goal_X and then Start_Y = Goal_Y then
         Out_Path.Count := 1;
         Out_Path.X (0) := Start_X;
         Out_Path.Y (0) := Start_Y;
         Out_Path.Found := True;
         return;
      end if;

      if Work_Addr /= System.Null_Address then
         declare
            Arena_Work : Path_Workspace with Address => Work_Addr, Import => True;
         begin
            Run_On_Work (Arena_Work);
         end;
      else
         Run_On_Work (Local_Work);
      end if;
   end Find_Path;

   procedure Smooth_Path
     (Map_W       : U16;
      Map_H       : U16;
      Col_Addr    : System.Address;
      Col_Bytes   : U64;
      Door_Clears : Door_Clear_Arr;
      Path        : in out Path_Result)
   is
      Anchor : Natural := 0;
      Last   : Natural;
      Next   : Natural;
      Kept   : Natural := 1;

      function Visible (A, B : Natural) return Boolean is
         X : I16 := Path.X (A);
         Y : I16 := Path.Y (A);
         DX : constant Integer_64 := abs (Integer_64 (Path.X (B)) - Integer_64 (X));
         DY : constant Integer_64 := abs (Integer_64 (Path.Y (B)) - Integer_64 (Y));
         SX : constant I16 := (if Path.X (B) > X then 1 else -1);
         SY : constant I16 := (if Path.Y (B) > Y then 1 else -1);
         IX, IY : Integer_64 := 0;
         Decision : Integer_64;

         function Walkable (TX, TY : I16) return Boolean is
         begin
            return Is_Walkable (TX, TY, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears);
         end Walkable;
      begin
         if not Walkable (X, Y) then return False; end if;
         --  Traverse tile boundaries in order; a corner touches both neighbors.
         while IX < DX or else IY < DY loop
            Decision := (1 + 2 * IX) * DY - (1 + 2 * IY) * DX;
            if Decision = 0 then
               if not Walkable (X + SX, Y) or else not Walkable (X, Y + SY) then
                  return False;
               end if;
               X := X + SX; Y := Y + SY;
               IX := IX + 1; IY := IY + 1;
            elsif Decision < 0 then
               X := X + SX; IX := IX + 1;
            else
               Y := Y + SY; IY := IY + 1;
            end if;
            if not Walkable (X, Y) then return False; end if;
         end loop;
         return True;
      end Visible;
   begin
      if not Path.Found or else Path.Count < 3 or else Path.Count > Max_Waypoints then
         return;
      end if;
      Last := Natural (Path.Count) - 1;
      while Anchor < Last loop
         Next := Anchor + 1;
         for J in reverse Anchor + 2 .. Last loop
            if Visible (Anchor, J) then
               Next := J;
               exit;
            end if;
         end loop;
         Path.X (Kept) := Path.X (Next);
         Path.Y (Kept) := Path.Y (Next);
         Anchor := Next;
         Kept := Kept + 1;
      end loop;
      Path.Count := U16 (Kept);
   end Smooth_Path;

end SoA.Pathfinding;

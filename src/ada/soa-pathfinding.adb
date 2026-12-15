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

   --  Helper methods and logic
   
   function Read_Tile_Mask16
     (Map_W, Map_H : U16;
      Addr : System.Address;
      Bytes : U64;
      Is_Mask16 : Boolean;
      TX, TY : I32) return U16
   is
      Idx : constant U64 := U64 (TY) * U64 (Map_W) + U64 (TX);
   begin
      if TX < 0 or else TY < 0 or else TX >= I32 (Map_W) or else TY >= I32 (Map_H) or else Addr = System.Null_Address then
         return 16#FFFF#;
      end if;
      if Bytes = 0 then return 0; end if;
      declare
         Mem : Storage_Array (0 .. Storage_Offset (Bytes - 1)) with Address => Addr, Import => True;
      begin
         if Is_Mask16 then
            if Idx * 2 + 1 >= Bytes then return 0; end if;
            return U16 (Mem (Storage_Offset (Idx * 2))) or Shift_Left (U16 (Mem (Storage_Offset (Idx * 2 + 1))), 8);
         else
            if Idx >= Bytes then return 0; end if;
            return (if Mem (Storage_Offset (Idx)) /= 0 then 16#FFFF# else 0);
         end if;
      end;
   end Read_Tile_Mask16;

   function Can_Stand_At
     (Px, Py       : I32;
      Actor_Radius : I32;
      Map_W, Map_H : U16;
      Col_Addr     : System.Address;
      Col_Bytes    : U64;
      Is_Mask16    : Boolean;
      Blockers     : Blocker_Arr := Empty_Blockers;
      Cur_X        : I32 := -1;
      Cur_Y        : I32 := -1) return Boolean
   is
      Rsum, Rsum2, DXN, DYN, D2N : Integer_64;
      DXO, DYO, D2O : Integer_64;
      R, R2 : Integer_64;
      TX0, TX1, TY0, TY1 : I32;
      Mask : U16;
      SX, SY : I32;
      CX, CY : I32;
      DX, DY : Integer_64;
   begin
      if Map_W = 0 or else Map_H = 0 then return False; end if;
      if Px < 24 or else Px >= I32 (Map_W) * 64 - 24 or else Py < 12 or else Py >= I32 (Map_H) * 32 - 12 then return False; end if;
      for B of Blockers loop
         if B.Active then
            Rsum := Integer_64 (Actor_Radius + B.Radius); Rsum2 := Rsum * Rsum;
            DXN := Integer_64 (Px - B.X); DYN := Integer_64 (2 * (Py - B.Y));
            D2N := DXN * DXN + DYN * DYN;
            if D2N < Rsum2 then
               if Cur_X >= 0 then
                  DXO := Integer_64 (Cur_X - B.X); DYO := Integer_64 (2 * (Cur_Y - B.Y)); D2O := DXO * DXO + DYO * DYO;
                  if D2O < Rsum2 and then D2N > D2O then null; else return False; end if;
               else
                  return False;
               end if;
            end if;
         end if;
      end loop;
      if Col_Addr /= System.Null_Address and then Col_Bytes > 0 then
         R := Integer_64 (Actor_Radius + 10); R2 := R * R;
         TX0 := I32'Max (0, (Px - I32 (R)) / 64); TX1 := I32'Min (I32 (Map_W) - 1, (Px + I32 (R)) / 64);
         TY0 := I32'Max (0, (Py - I32 (R) / 2 - 4) / 32); TY1 := I32'Min (I32 (Map_H) - 1, (Py + I32 (R) / 2 + 4) / 32);
         for TY in TY0 .. TY1 loop
            for TX in TX0 .. TX1 loop
               Mask := Read_Tile_Mask16 (Map_W, Map_H, Col_Addr, Col_Bytes, Is_Mask16, TX, TY);
               if Mask /= 0 then
                  for Bit in 0 .. 15 loop
                     if (Mask and Shift_Left (U16'(1), Bit)) /= 0 then
                        SX := I32 (Bit mod 4); SY := I32 (3 - Bit / 4);
                        CX := TX * 64 + SX * 16 + 8; CY := TY * 32 + SY * 8 + 4;
                        DX := Integer_64 (Px - CX); DY := Integer_64 (2 * (Py - CY));
                        if DX * DX + DY * DY < R2 then return False; end if;
                     end if;
                  end loop;
               end if;
            end loop;
         end loop;
      end if;
      return True;
   end Can_Stand_At;

   procedure Find_Path_Px
     (Start_Px     : I32;
      Start_Py     : I32;
      Goal_Px      : I32;
      Goal_Py      : I32;
      Actor_Radius : I32;
      Map_W        : U16;
      Map_H        : U16;
      Col_Addr     : System.Address;
      Col_Bytes    : U64;
      Is_Mask16    : Boolean;
      Blockers     : Blocker_Arr;
      Out_Path     : out Path_Result)
   is
      function Cell_Ok (GX, GY : I32) return Boolean is
        (GX >= 0 and then GY >= 0 and then GX < I32 (Map_W) * 2 and then GY < I32 (Map_H) * 2
         and then Can_Stand_At
           (GX * 32 + 16, GY * 16 + 8, Actor_Radius, Map_W, Map_H, Col_Addr, Col_Bytes, Is_Mask16, Blockers));

      SGX : constant I32 := (if Map_W > 0 then I32'Max (0, I32'Min (I32 (Map_W) * 2 - 1, Start_Px / 32)) else 0);
      SGY : constant I32 := (if Map_H > 0 then I32'Max (0, I32'Min (I32 (Map_H) * 2 - 1, Start_Py / 16)) else 0);
      GGX : constant I32 := (if Map_W > 0 then I32'Max (0, I32'Min (I32 (Map_W) * 2 - 1, Goal_Px / 32)) else 0);
      GGY : constant I32 := (if Map_H > 0 then I32'Max (0, I32'Min (I32 (Map_H) * 2 - 1, Goal_Py / 16)) else 0);
      Cur_SGX : I32 := SGX;
      Cur_SGY : I32 := SGY;
      Cur_GGX : I32 := GGX;
      Cur_GGY : I32 := GGY;
      Found_Cell : Boolean := False;
      Work_Addr : constant System.Address :=
        SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Path_Off);
      Local_Work : Path_Workspace;
      DX_Arr : constant array (0 .. 7) of I16 := (1, -1, 0, 0, 1, 1, -1, -1);
      DY_Arr : constant array (0 .. 7) of I16 := (0, 0, 1, -1, 1, -1, 1, -1);

      procedure Run_Px_On_Work (W : in out Path_Workspace) is
         SX16 : constant I16 := I16 (Cur_SGX);
         SY16 : constant I16 := I16 (Cur_SGY);
         GX16 : constant I16 := I16 (Cur_GGX);
         GY16 : constant I16 := I16 (Cur_GGY);
         Node_Count : Natural := 1;
         Best_Idx   : Integer;
         Best_F     : I32;
         NX, NY     : I16;
         Found_Slot : Integer;
         Goal_Node  : Integer := -1;
         Cur        : Integer;
         Step_Cost  : I32;
         Rev_X      : Node_I16_Arr := (others => 0);
         Rev_Y      : Node_I16_Arr := (others => 0);
         Rev_N      : Natural := 0;

         function Cell_Seg_Clear (X0, Y0, X1, Y1 : I16) return Boolean is
            AX : I16 := X0;
            AY : I16 := Y0;
            DX : constant Integer_64 := abs (Integer_64 (X1) - Integer_64 (X0));
            DY : constant Integer_64 := abs (Integer_64 (Y1) - Integer_64 (Y0));
            SX : constant I16 := (if X1 > X0 then 1 else -1);
            SY : constant I16 := (if Y1 > Y0 then 1 else -1);
            IX, IY : Integer_64 := 0;
            Dec : Integer_64;
         begin
            while IX < DX or else IY < DY loop
               Dec := (1 + 2 * IX) * DY - (1 + 2 * IY) * DX;
               if Dec = 0 then
                  if not Cell_Ok (I32 (AX + SX), I32 (AY)) or else not Cell_Ok (I32 (AX), I32 (AY + SY)) then
                     return False;
                  end if;
                  AX := AX + SX; AY := AY + SY;
                  IX := IX + 1; IY := IY + 1;
               elsif Dec < 0 then
                  AX := AX + SX; IX := IX + 1;
               else
                  AY := AY + SY; IY := IY + 1;
               end if;
               if not Cell_Ok (I32 (AX), I32 (AY)) then return False; end if;
            end loop;
            return True;
         end Cell_Seg_Clear;
      begin
         W.State := (others => 0);
         W.Open_X (0) := SX16;
         W.Open_Y (0) := SY16;
         W.G_Score (0) := 0;
         W.F_Score (0) := Heuristic (SX16, SY16, GX16, GY16);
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

            if W.Open_X (Best_Idx) = GX16 and then W.Open_Y (Best_Idx) = GY16 then
               Goal_Node := Best_Idx;
               exit;
            end if;
            W.State (Best_Idx) := 2;

            for Dir in 0 .. 7 loop
               Step_Cost := (if Dir < 4 then 10 else 14);
               NX := W.Open_X (Best_Idx) + DX_Arr (Dir);
               NY := W.Open_Y (Best_Idx) + DY_Arr (Dir);
               if Cell_Ok (I32 (NX), I32 (NY))
                 and then (Dir < 4 or else
                   (Cell_Ok (I32 (NX), I32 (W.Open_Y (Best_Idx)))
                    and then Cell_Ok (I32 (W.Open_X (Best_Idx)), I32 (NY))))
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
                          Heuristic (NX, NY, GX16, GY16);
                        W.Parent_Idx (Found_Slot) := I16 (Best_Idx);
                     end if;
                  elsif Node_Count < Max_Nodes then
                     W.Open_X (Node_Count) := NX;
                     W.Open_Y (Node_Count) := NY;
                     W.G_Score (Node_Count) := W.G_Score (Best_Idx) + Step_Cost;
                     W.F_Score (Node_Count) := W.G_Score (Node_Count) +
                       Heuristic (NX, NY, GX16, GY16);
                     W.Parent_Idx (Node_Count) := I16 (Best_Idx);
                     W.State (Node_Count) := 1;
                     Node_Count := Node_Count + 1;
                  end if;
               end if;
            end loop;
         end loop;

         if Goal_Node < 0 then
            --  Fall back to closest reached node to goal
            Best_F := I32'Last;
            for I in 0 .. Node_Count - 1 loop
               if W.State (I) /= 0 then
                  declare
                     H : constant I32 := Heuristic (W.Open_X (I), W.Open_Y (I), GX16, GY16);
                  begin
                     if H < Best_F then
                        Best_F := H;
                        Goal_Node := I;
                     end if;
                  end;
               end if;
            end loop;
         end if;

         if Goal_Node >= 0 then
            Cur := Goal_Node;
            while Cur >= 0 and then Rev_N < Max_Nodes loop
               Rev_X (Rev_N) := W.Open_X (Cur);
               Rev_Y (Rev_N) := W.Open_Y (Cur);
               Rev_N := Rev_N + 1;
               Cur := Integer (W.Parent_Idx (Cur));
            end loop;
            if Cur >= 0 then return; end if;

            --  Greedy smooth along full raw path directly into Out_Path (up to 32 waypoints for Save_Slab)
            declare
               Fwd_X : Node_I16_Arr := (others => 0);
               Fwd_Y : Node_I16_Arr := (others => 0);
               Anchor : Natural := 0;
               Next_I : Natural;
               Max_Out : constant Natural := 31;
               Kept : Natural := 1;
            begin
               for K in 0 .. Rev_N - 1 loop
                  Fwd_X (K) := Rev_X (Rev_N - 1 - K);
                  Fwd_Y (K) := Rev_Y (Rev_N - 1 - K);
               end loop;
               Out_Path.X (0) := Fwd_X (0);
               Out_Path.Y (0) := Fwd_Y (0);
               while Anchor < Rev_N - 1 and then Kept <= Max_Out loop
                  Next_I := Anchor + 1;
                  for J in reverse Anchor + 1 .. Rev_N - 1 loop
                     if Cell_Seg_Clear (Fwd_X (Anchor), Fwd_Y (Anchor), Fwd_X (J), Fwd_Y (J)) then
                        Next_I := J;
                        exit;
                     end if;
                  end loop;
                  Out_Path.X (Kept) := Fwd_X (Next_I);
                  Out_Path.Y (Kept) := Fwd_Y (Next_I);
                  Kept := Kept + 1;
                  Anchor := Next_I;
               end loop;
               Out_Path.Count := U16 (Kept);
               Out_Path.Found := True;
            end;
         end if;
      end Run_Px_On_Work;
   begin
      Out_Path := (Count => 0, X => (others => 0), Y => (others => 0), Found => False);
      if Map_W = 0 or else Map_H = 0 then return; end if;

      if not Cell_Ok (GGX, GGY) then
         for Step in 1 .. 24 loop
            Cur_GGX := GGX + ((SGX - GGX) * I32 (Step)) / 24;
            Cur_GGY := GGY + ((SGY - GGY) * I32 (Step)) / 24;
            if Cell_Ok (Cur_GGX, Cur_GGY) then Found_Cell := True; exit; end if;
         end loop;
         if not Found_Cell then return; end if;
      end if;

      if not Cell_Ok (SGX, SGY) then
         Found_Cell := False;
         for DY in -1 .. 1 loop
            for DX in -1 .. 1 loop
               if Cell_Ok (SGX + I32 (DX), SGY + I32 (DY)) then
                  Cur_SGX := SGX + I32 (DX); Cur_SGY := SGY + I32 (DY);
                  Found_Cell := True; exit;
               end if;
            end loop;
            if Found_Cell then exit; end if;
         end loop;
         if not Found_Cell then return; end if;
      end if;

      if Cur_SGX = Cur_GGX and then Cur_SGY = Cur_GGY then
         Out_Path.Count := 1;
         Out_Path.X (0) := I16 (Cur_GGX);
         Out_Path.Y (0) := I16 (Cur_GGY);
         Out_Path.Found := True;
         return;
      end if;

      if Work_Addr /= System.Null_Address then
         declare
            Arena_Work : Path_Workspace with Address => Work_Addr, Import => True;
         begin
            Run_Px_On_Work (Arena_Work);
         end;
      else
         Run_Px_On_Work (Local_Work);
      end if;
   end Find_Path_Px;

   function Has_Line_Of_Sight
     (X1, Y1, X2, Y2 : I32;
      Map_W, Map_H   : U16;
      Los_Addr       : System.Address;
      Los_Bytes      : U64;
      Is_Mask16      : Boolean;
      Blockers       : Blocker_Arr := Empty_Blockers) return Boolean
   is
      DX : constant I32 := X2 - X1; DY : constant I32 := Y2 - Y1;
      Steps : constant I32 := I32'Max (1, I32'Max (abs (DX) / 8, abs (DY) / 4));
      PX, PY : I32;
      TX, TY : I32;
      M : U16;
      SX, SY, Bit : Natural;
      R2 : Integer_64;
   begin
      for K in 1 .. Steps - 1 loop
         PX := X1 + I32 ((Integer_64 (DX) * Integer_64 (K)) / Integer_64 (Steps));
         PY := Y1 + I32 ((Integer_64 (DY) * Integer_64 (K)) / Integer_64 (Steps));
         TX := PX / 64; TY := PY / 32;
         if TX >= 0 and then TY >= 0 and then TX < I32 (Map_W) and then TY < I32 (Map_H) then
            if Los_Addr /= System.Null_Address and then Los_Bytes > 0 then
               M := Read_Tile_Mask16 (Map_W, Map_H, Los_Addr, Los_Bytes, Is_Mask16, TX, TY);
               SX := Natural ((PX mod 64) / 16); SY := Natural ((PY mod 32) / 8);
               Bit := SX + (3 - SY) * 4;
               if (M and Shift_Left (U16'(1), Bit)) /= 0 then return False; end if;
            end if;
         end if;
         for B of Blockers loop
            if B.Active and then B.Blocks_Los then
               R2 := Integer_64 (B.Radius) * Integer_64 (B.Radius);
               if not (Integer_64(X1-B.X)**2 + (2*Integer_64(Y1-B.Y))**2 < R2) and 
                  not (Integer_64(X2-B.X)**2 + (2*Integer_64(Y2-B.Y))**2 < R2) and
                  Integer_64 (PX - B.X)**2 + (2 * Integer_64 (PY - B.Y))**2 < R2 then return False; end if;
            end if;
         end loop;
      end loop;
      return True;
   end Has_Line_Of_Sight;

   procedure Update_Fog_Of_War
     (Hero_X, Hero_Y : I32;
      Map_W, Map_H   : U16;
      Los_Addr       : System.Address;
      Los_Bytes      : U64;
      Is_Mask16      : Boolean;
      Blockers       : Blocker_Arr;
      Fog_Addr       : System.Address;
      Fog_Cap        : U64)
   is
      Fog_W : constant I32 := I32 (Map_W) * 2; Fog_H : constant I32 := I32 (Map_H) * 2;
      Tot : constant U64 := U64 (Fog_W) * U64 (Fog_H);
      HCX : constant I32 := Hero_X / 32; HCY : constant I32 := Hero_Y / 16;
      SX0, SX1, SY0, SY1 : I32;
      TX, TY : I32;
      DX, DY : Integer_64;
   begin
      if Fog_Addr = System.Null_Address or else Tot = 0 or else Tot > Fog_Cap then return; end if;
      declare
         Fog : Storage_Array (0 .. Storage_Offset (Tot - 1)) with Address => Fog_Addr, Import => True;
      begin
         for I in 0 .. Storage_Offset (Tot - 1) loop
            if Fog (I) = 2 then Fog (I) := 1; end if;
         end loop;
         SX0 := I32'Max (0, HCX - 15); SX1 := I32'Min (Fog_W - 1, HCX + 15);
         SY0 := I32'Max (0, HCY - 15); SY1 := I32'Min (Fog_H - 1, HCY + 15);
         for SY in SY0 .. SY1 loop
            for SX in SX0 .. SX1 loop
               TX := SX * 32 + 16; TY := SY * 16 + 8;
               DX := Integer_64 (TX - Hero_X); DY := Integer_64 (2 * (TY - Hero_Y));
               if DX * DX + DY * DY <= 230_400 and then Has_Line_Of_Sight (Hero_X, Hero_Y, TX, TY, Map_W, Map_H, Los_Addr, Los_Bytes, Is_Mask16, Blockers) then
                  Fog (Storage_Offset (SY * Fog_W + SX)) := 2;
               end if;
            end loop;
         end loop;
      end;
   end Update_Fog_Of_War;

   function Get_Fog_Cell
     (Px, Py       : I32;
      Map_W, Map_H : U16;
      Fog_Addr     : System.Address;
      Fog_Cap      : U64) return U8
   is
      Fog_W : constant I32 := I32 (Map_W) * 2;
      SX : constant I32 := Px / 32; SY : constant I32 := Py / 16;
      Tot : constant U64 := U64 (Fog_W) * U64 (I32 (Map_H) * 2);
   begin
      if SX < 0 or else SY < 0 or else SX >= Fog_W or else SY >= I32 (Map_H) * 2 then return 0; end if;
      if Fog_Addr = System.Null_Address or else Tot > Fog_Cap then return 2; end if;
      declare
         Fog : Storage_Array (0 .. Storage_Offset (Tot - 1)) with Address => Fog_Addr, Import => True;
      begin
         return U8 (Fog (Storage_Offset (SY * Fog_W + SX)));
      end;
   end Get_Fog_Cell;

end SoA.Pathfinding;

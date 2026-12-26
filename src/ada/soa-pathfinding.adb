with Interfaces; use Interfaces;
with System.Storage_Elements;
with SoA.Arenas;

package body SoA.Pathfinding is
   use System;
   use System.Storage_Elements;

   subtype I64 is Integer_64;

   type Node_I16_Arr is array (0 .. Max_Nodes - 1) of I16;
   type Node_I32_Arr is array (0 .. Max_Nodes - 1) of I32;
   type Node_U8_Arr  is array (0 .. Max_Nodes - 1) of U8;
   type Heap_Arr    is array (1 .. Max_Nodes) of I16;
   type Hash_Arr    is array (0 .. 2_047) of I16;

   type Path_Workspace is record
      Open_X      : Node_I16_Arr;
      Open_Y      : Node_I16_Arr;
      G_Score     : Node_I32_Arr;
      F_Score     : Node_I32_Arr;
      Parent_Idx  : Node_I16_Arr;
      State       : Node_U8_Arr;
      Heap        : Heap_Arr;
      Heap_Pos    : Node_I16_Arr;
      Hash_Tab    : Hash_Arr;
   end record;
   pragma Compile_Time_Error
     (Path_Workspace'Size / 8 > 786_432, "Path_Workspace exceeds its level arena slice");

   function Hash_Slot (X, Y : I16) return Natural is
     (Natural (((Unsigned_32 (Unsigned_16'Mod (X)) * 73_856_093)
                xor (Unsigned_32 (Unsigned_16'Mod (Y)) * 19_349_663)) and 2_047));

   function Hash_Find (W : Path_Workspace; X, Y : I16) return Integer is
      Slot : Natural := Hash_Slot (X, Y);
      Node : Integer;
   begin
      for Probe in Hash_Arr'Range loop
         pragma Unreferenced (Probe);
         Node := Integer (W.Hash_Tab (Slot));
         exit when Node = -1;
         if W.Open_X (Node) = X and then W.Open_Y (Node) = Y then
            return Node;
         end if;
         Slot := (Slot + 1) mod Hash_Arr'Length;
      end loop;
      return -1;
   end Hash_Find;

   --  Called only for new nodes. The table has twice as many slots as nodes.
   procedure Hash_Insert (W : in out Path_Workspace; Node : Natural) is
      Slot : Natural := Hash_Slot (W.Open_X (Node), W.Open_Y (Node));
   begin
      for Probe in Hash_Arr'Range loop
         pragma Unreferenced (Probe);
         if W.Hash_Tab (Slot) = -1 then
            W.Hash_Tab (Slot) := I16 (Node);
            return;
         end if;
         Slot := (Slot + 1) mod Hash_Arr'Length;
      end loop;
   end Hash_Insert;

   function Node_Less (W : Path_Workspace; A, B : Natural) return Boolean is
     (W.F_Score (A) < W.F_Score (B)
      or else (W.F_Score (A) = W.F_Score (B) and then A < B));

   procedure Heap_Decrease_Key (W : in out Path_Workspace; Node : Natural) is
      Pos : Natural := Natural (W.Heap_Pos (Node));
      Parent, Parent_Node : Natural;
   begin
      while Pos > 1 loop
         Parent := Pos / 2;
         Parent_Node := Natural (W.Heap (Parent));
         exit when not Node_Less (W, Node, Parent_Node);
         W.Heap (Pos) := I16 (Parent_Node);
         W.Heap_Pos (Parent_Node) := I16 (Pos);
         Pos := Parent;
      end loop;
      W.Heap (Pos) := I16 (Node);
      W.Heap_Pos (Node) := I16 (Pos);
   end Heap_Decrease_Key;

   procedure Heap_Push (W : in out Path_Workspace; Heap_Size : in out Natural; Node : Natural) is
   begin
      Heap_Size := Heap_Size + 1;
      W.Heap_Pos (Node) := I16 (Heap_Size);
      Heap_Decrease_Key (W, Node);
   end Heap_Push;

   procedure Heap_Pop
     (W : in out Path_Workspace; Heap_Size : in out Natural; Node : out Natural)
   is
      Pos : Natural := 1;
      Last_Node : constant Natural := Natural (W.Heap (Heap_Size));
      Child, Child_Node : Natural;
   begin
      Node := Natural (W.Heap (1));
      W.Heap_Pos (Node) := -1;
      Heap_Size := Heap_Size - 1;
      if Heap_Size = 0 then return; end if;

      while Pos <= Heap_Size / 2 loop
         Child := Pos * 2;
         if Child < Heap_Size and then
           Node_Less (W, Natural (W.Heap (Child + 1)), Natural (W.Heap (Child)))
         then
            Child := Child + 1;
         end if;
         Child_Node := Natural (W.Heap (Child));
         exit when not Node_Less (W, Child_Node, Last_Node);
         W.Heap (Pos) := I16 (Child_Node);
         W.Heap_Pos (Child_Node) := I16 (Pos);
         Pos := Child;
      end loop;
      W.Heap (Pos) := I16 (Last_Node);
      W.Heap_Pos (Last_Node) := I16 (Pos);
   end Heap_Pop;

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
      if X < 0 or else Y < 0 or else I32 (X) >= I32 (Map_W)
        or else I32 (Y) >= I32 (Map_H)
      then
         return False;
      end if;
      if Col_Addr = System.Null_Address or else Col_Bytes = 0 then
         return True;
      end if;
      Idx := U64 (Y) * U64 (Map_W) + U64 (X);
      if Idx >= Col_Bytes or else Idx > U64 (Storage_Offset'Last) then
         return False;
      end if;
      declare
         Col_Map : Storage_Array (0 .. Storage_Offset (Idx))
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

   function Tile_Seg_Clear
     (X0, Y0, X1, Y1 : I16;
      Map_W, Map_H   : U16;
      Col_Addr       : System.Address;
      Col_Bytes      : U64;
      Door_Clears    : Door_Clear_Arr) return Boolean
   is
      X : I16 := X0;
      Y : I16 := Y0;
      DX : constant I64 := abs (I64 (X1) - I64 (X0));
      DY : constant I64 := abs (I64 (Y1) - I64 (Y0));
      SX : constant I16 := (if X1 > X0 then 1 else -1);
      SY : constant I16 := (if Y1 > Y0 then 1 else -1);
      IX, IY : I64 := 0;
      Decision : I64;

      function Walkable (TX, TY : I16) return Boolean is
        (Is_Walkable (TX, TY, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears));
   begin
      if not Walkable (X, Y) then return False; end if;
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
   end Tile_Seg_Clear;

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
      DX_Arr : constant array (0 .. 7) of I16 := (1, -1, 0, 0, 1, 1, -1, -1);
      DY_Arr : constant array (0 .. 7) of I16 := (0, 0, 1, -1, 1, -1, 1, -1);

      procedure Run_On_Work (W : in out Path_Workspace) is
         Node_Count : Natural := 1;
         Heap_Size  : Natural := 0;
         Best_Idx   : Natural;
         Best_F     : I32;
         NX, NY     : I16;
         Found_Slot : Integer;
         Goal_Node  : Integer := -1;
         Cur        : Integer;
         Rev_X      : Node_I16_Arr;
         Rev_Y      : Node_I16_Arr;
         Rev_N      : Natural := 0;
         Step_Cost  : I32;
         Reached_Goal : Boolean := False;
      begin
         W.Hash_Tab := (others => -1);
         W.Heap_Pos := (others => -1);
         W.State := (others => 0);
         W.Open_X (0) := Start_X;
         W.Open_Y (0) := Start_Y;
         W.G_Score (0) := 0;
         W.F_Score (0) := Heuristic (Start_X, Start_Y, Goal_X, Goal_Y);
         W.Parent_Idx (0) := -1;
         W.State (0) := 1;
         Hash_Insert (W, 0);
         Heap_Push (W, Heap_Size, 0);

         for Iter in 1 .. Max_Nodes loop
            pragma Unreferenced (Iter);
            exit when Heap_Size = 0;
            Heap_Pop (W, Heap_Size, Best_Idx);

            if W.Open_X (Best_Idx) = Goal_X and then W.Open_Y (Best_Idx) = Goal_Y then
               Goal_Node := Best_Idx;
               Reached_Goal := True;
               exit;
            end if;
            W.State (Best_Idx) := 2;

            for Dir in 0 .. 7 loop
               Step_Cost := (if Dir < 4 then 10 else 14);
               if I32 (W.Open_X (Best_Idx)) + I32 (DX_Arr (Dir)) not in I32 (I16'First) .. I32 (I16'Last)
                 or else I32 (W.Open_Y (Best_Idx)) + I32 (DY_Arr (Dir)) not in I32 (I16'First) .. I32 (I16'Last)
               then
                  goto Next_Tile;
               end if;
               NX := W.Open_X (Best_Idx) + DX_Arr (Dir);
               NY := W.Open_Y (Best_Idx) + DY_Arr (Dir);
               if Is_Walkable (NX, NY, Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
                 and then (Dir < 4 or else
                   (Is_Walkable (NX, W.Open_Y (Best_Idx), Map_W, Map_H,
                                 Col_Addr, Col_Bytes, Door_Clears)
                    and then Is_Walkable (W.Open_X (Best_Idx), NY, Map_W, Map_H,
                                          Col_Addr, Col_Bytes, Door_Clears)))
               then
                  Found_Slot := Hash_Find (W, NX, NY);
                  if Found_Slot >= 0 then
                     if W.State (Found_Slot) = 1 and then
                        W.G_Score (Best_Idx) + Step_Cost < W.G_Score (Found_Slot)
                     then
                        W.G_Score (Found_Slot) := W.G_Score (Best_Idx) + Step_Cost;
                        W.F_Score (Found_Slot) := W.G_Score (Found_Slot) +
                          Heuristic (NX, NY, Goal_X, Goal_Y);
                        W.Parent_Idx (Found_Slot) := I16 (Best_Idx);
                        Heap_Decrease_Key (W, Found_Slot);
                     end if;
                  elsif Node_Count < Max_Nodes then
                     W.Open_X (Node_Count) := NX;
                     W.Open_Y (Node_Count) := NY;
                     W.G_Score (Node_Count) := W.G_Score (Best_Idx) + Step_Cost;
                     W.F_Score (Node_Count) := W.G_Score (Node_Count) +
                       Heuristic (NX, NY, Goal_X, Goal_Y);
                     W.Parent_Idx (Node_Count) := I16 (Best_Idx);
                     W.State (Node_Count) := 1;
                     Hash_Insert (W, Node_Count);
                     Heap_Push (W, Heap_Size, Node_Count);
                     Node_Count := Node_Count + 1;
                  end if;
               end if;
               <<Next_Tile>>
               null;
            end loop;
         end loop;

         if Goal_Node < 0 then
            Best_F := I32'Last;
            for I in 0 .. Node_Count - 1 loop
               if Heuristic (W.Open_X (I), W.Open_Y (I), Goal_X, Goal_Y) < Best_F then
                  Best_F := Heuristic (W.Open_X (I), W.Open_Y (I), Goal_X, Goal_Y);
                  Goal_Node := I;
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

            declare
               Fwd_X, Fwd_Y : Node_I16_Arr;
               Anchor : Natural := 0;
               Next_I : Natural;
               Kept   : Natural := 1;
            begin
               for K in 0 .. Rev_N - 1 loop
                  Fwd_X (K) := Rev_X (Rev_N - 1 - K);
                  Fwd_Y (K) := Rev_Y (Rev_N - 1 - K);
               end loop;
               Out_Path.X (0) := Fwd_X (0);
               Out_Path.Y (0) := Fwd_Y (0);
               while Anchor < Rev_N - 1 and then Kept < Max_Waypoints loop
                  Next_I := Anchor + 1;
                  for J in reverse Anchor + 1 .. Rev_N - 1 loop
                     if Tile_Seg_Clear (Fwd_X (Anchor), Fwd_Y (Anchor), Fwd_X (J), Fwd_Y (J),
                                        Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
                     then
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
               Out_Path.Path_Partial := not Reached_Goal or else Anchor /= Rev_N - 1;
            end;
         end if;
      end Run_On_Work;
   begin
      Out_Path := (others => <>);
      Out_Path.Path_Partial := True;
      if Map_W = 0 or else Map_H = 0
        or else Map_W > U16 (I16'Last) or else Map_H > U16 (I16'Last)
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
         Out_Path.Path_Partial := False;
         return;
      end if;

      if Work_Addr /= System.Null_Address then
         declare
            Arena_Work : Path_Workspace with Address => Work_Addr, Import => True;
         begin
            Run_On_Work (Arena_Work);
         end;
      else
         declare
            Local_Work : Path_Workspace;
         begin
            Run_On_Work (Local_Work);
         end;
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

   begin
      if Map_W > U16 (I16'Last) or else Map_H > U16 (I16'Last)
        or else not Path.Found or else Path.Count < 3 or else Path.Count > Max_Waypoints then
         return;
      end if;
      Last := Natural (Path.Count) - 1;
      while Anchor < Last loop
         Next := Anchor + 1;
         for J in reverse Anchor + 2 .. Last loop
            if Tile_Seg_Clear (Path.X (Anchor), Path.Y (Anchor), Path.X (J), Path.Y (J),
                               Map_W, Map_H, Col_Addr, Col_Bytes, Door_Clears)
            then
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

   function Read_Tile_Mask16
     (Map_W    : U16;
      Addr     : System.Address;
      Bytes    : U64;
      Is_Mask16 : Boolean;
      TX, TY   : I64) return U16
   is
      Idx : constant U64 := U64 (TY) * U64 (Map_W) + U64 (TX);
      Off : constant U64 := (if Is_Mask16 then Idx * 2 else Idx);
      Last : constant U64 := (if Is_Mask16 then Off + 1 else Off);
   begin
      if Addr = System.Null_Address or else Last >= Bytes
        or else Last > U64 (Storage_Offset'Last)
      then
         return 16#FFFF#;
      end if;
      declare
         Mem : Storage_Array (0 .. Storage_Offset (Last)) with Address => Addr, Import => True;
         Low : constant U16 := U16 (Mem (Storage_Offset (Off)));
      begin
         if Is_Mask16 then
            return Low or Shift_Left (U16 (Mem (Storage_Offset (Last))), 8);
         end if;
         return (if Low /= 0 then 16#FFFF# else 0);
      end;
   end Read_Tile_Mask16;

   function In_Walk_Area (X, Y : I32; Map_W, Map_H : U16) return Boolean is
     (X >= 24 and then X < I32 (Map_W) * 64 - 24
      and then Y >= 12 and then Y < I32 (Map_H) * 32 - 12);

   function Circle_Contains (DX, DY, R : I64; Touch : Boolean) return Boolean is
      X : constant I64 := abs DX;
      Y : constant I64 := abs DY;
      Rest, Y2 : U64;
   begin
      if X > R or else Y > R then return False; end if;
      --  Bound each square before converting and subtract before adding.
      Rest := U64 (R) ** 2 - U64 (X) ** 2;
      Y2 := U64 (Y) ** 2;
      return Y2 < Rest or else (Touch and then Y2 = Rest);
   end Circle_Contains;

   --  Geometry uses map coordinates with Y doubled. Segment endpoints have
   --  already been bounded by the map, so the dot and cross products fit I64.
   type Segment is record
      X, Y, DX, DY : I64;
   end record;

   function Make_Segment (X0, Y0, X1, Y1 : I32) return Segment is
     (I64 (X0), 2 * I64 (Y0), I64 (X1) - I64 (X0), 2 * (I64 (Y1) - I64 (Y0)));

   function Hits_Circle (S : Segment; X, Y, R : I64; Touch : Boolean) return Boolean is
      AX : constant I64 := X - S.X;
      AY : constant I64 := Y - S.Y;
      Dot : constant I64 := AX * S.DX + AY * S.DY;
      Len2 : constant I64 := S.DX ** 2 + S.DY ** 2;
      Cross2, Limit : Long_Long_Float;
   begin
      if Dot <= 0 then return Circle_Contains (AX, AY, R, Touch); end if;
      if Dot >= Len2 then return Circle_Contains (AX - S.DX, AY - S.DY, R, Touch); end if;
      Cross2 := Long_Long_Float (AX * S.DY - AY * S.DX) ** 2;
      Limit := Long_Long_Float (Len2) * Long_Long_Float (R) ** 2;
      return Cross2 < Limit or else (Touch and then Cross2 = Limit);
   end Hits_Circle;

   function Hits_Box (S : Segment; X, Y, Half_W, Half_H : I64) return Boolean is
      AX : constant I64 := S.X - X;
      AY : constant I64 := S.Y - Y;
      BX : constant I64 := AX + S.DX;
      BY : constant I64 := AY + S.DY;
   begin
      return I64'Min (AX, BX) <= Half_W and then I64'Max (AX, BX) >= -Half_W
        and then I64'Min (AY, BY) <= Half_H and then I64'Max (AY, BY) >= -Half_H
        and then abs (AX * S.DY - AY * S.DX)
          <= Half_W * abs S.DY + Half_H * abs S.DX;
   end Hits_Box;

   function Mask_Clear
     (S : Segment; R : I64; Map_W, Map_H : U16;
      Addr : System.Address; Bytes : U64; Is_Mask16 : Boolean) return Boolean
   is
      Last_X : constant I64 := S.X + S.DX;
      Last_Y : constant I64 := S.Y + S.DY;
      Low_Y  : constant I64 := I64'Min (S.Y, Last_Y);
      High_Y : constant I64 := I64'Max (S.Y, Last_Y);
      X0, X1, CX, CY : I64;
      Mask : U16;
   begin
      if Bytes = 0 then return True; end if;
      for TY in I64'Max (0, (Low_Y - R - 1) / 64)
        .. I64'Min (I64 (Map_H) - 1, (High_Y + R) / 64)
      loop
         --  Limit each tile row to the swept area's X range.
         X0 := S.X;
         X1 := Last_X;
         if S.DY /= 0 then
            X0 := S.X + S.DX * (I64'Max (Low_Y, TY * 64 - R) - S.Y) / S.DY;
            X1 := S.X + S.DX * (I64'Min (High_Y, TY * 64 + 64 + R) - S.Y) / S.DY;
         end if;
         for TX in I64'Max (0, (I64'Min (X0, X1) - R - 2) / 64)
           .. I64'Min (I64 (Map_W) - 1, (I64'Max (X0, X1) + R + 1) / 64)
         loop
            Mask := Read_Tile_Mask16 (Map_W, Addr, Bytes, Is_Mask16, TX, TY);
            if Mask /= 0 then
               for Bit in 0 .. 15 loop
                  if (Mask and Shift_Left (U16'(1), Bit)) /= 0 then
                     CX := TX * 64 + I64 (Bit mod 4) * 16 + 8;
                     CY := TY * 64 + I64 (3 - Bit / 4) * 16 + 8;
                     if S.DX = 0 and then S.DY = 0 then
                        if Circle_Contains (I64'Max (0, abs (S.X - CX) - 8),
                                            I64'Max (0, abs (S.Y - CY) - 8), R, True)
                        then
                           return False;
                        end if;
                     elsif Hits_Box (S, CX, CY, 8 + R, 8)
                       or else (R > 0 and then
                         (Hits_Box (S, CX, CY, 8, 8 + R)
                          or else Hits_Circle (S, CX - 8, CY - 8, R, True)
                          or else Hits_Circle (S, CX - 8, CY + 8, R, True)
                          or else Hits_Circle (S, CX + 8, CY - 8, R, True)
                          or else Hits_Circle (S, CX + 8, CY + 8, R, True)))
                     then
                        return False;
                     end if;
                  end if;
               end loop;
            end if;
         end loop;
      end loop;
      return True;
   end Mask_Clear;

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
      R, DX, DY, Old_DX, Old_DY : I64;
   begin
      if Actor_Radius < 0 or else not In_Walk_Area (Px, Py, Map_W, Map_H) then
         return False;
      end if;
      for B of Blockers loop
         if B.Active and then B.Radius > 0 then
            R := I64 (Actor_Radius) + I64 (B.Radius);
            DX := I64 (Px) - I64 (B.X);
            DY := 2 * (I64 (Py) - I64 (B.Y));
            if Circle_Contains (DX, DY, R, False) then
               if Cur_X < 0 then return False; end if;
               Old_DX := I64 (Cur_X) - I64 (B.X);
               Old_DY := 2 * (I64 (Cur_Y) - I64 (B.Y));
               if not Circle_Contains (Old_DX, Old_DY, R, False)
                 or else Long_Long_Float (DX) ** 2 + Long_Long_Float (DY) ** 2
                   <= Long_Long_Float (Old_DX) ** 2 + Long_Long_Float (Old_DY) ** 2
               then
                  return False;
               end if;
            end if;
         end if;
      end loop;
      return Mask_Clear (Make_Segment (Px, Py, Px, Py), I64 (Actor_Radius),
                         Map_W, Map_H, Col_Addr, Col_Bytes, Is_Mask16);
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
        (Map_W > 0 and then Map_H > 0
         and then GX >= 0 and then GY >= 0 and then GX < I32 (Map_W) * 2 and then GY < I32 (Map_H) * 2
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
      Goal_Adjusted : Boolean := False;
      Work_Addr : constant System.Address :=
        SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Path_Off);
      DX_Arr : constant array (0 .. 7) of I16 := (1, -1, 0, 0, 1, 1, -1, -1);
      DY_Arr : constant array (0 .. 7) of I16 := (0, 0, 1, -1, 1, -1, 1, -1);

      procedure Run_Px_On_Work (W : in out Path_Workspace) is
         SX16 : constant I16 := I16 (Cur_SGX);
         SY16 : constant I16 := I16 (Cur_SGY);
         GX16 : constant I16 := I16 (Cur_GGX);
         GY16 : constant I16 := I16 (Cur_GGY);
         Node_Count : Natural := 1;
         Heap_Size  : Natural := 0;
         Best_Idx   : Natural;
         Best_F     : I32;
         NX, NY     : I16;
         Found_Slot : Integer;
         Goal_Node  : Integer := -1;
         Cur        : Integer;
         Step_Cost  : I32;
         Rev_X      : Node_I16_Arr := (others => 0);
         Rev_Y      : Node_I16_Arr := (others => 0);
         Rev_N      : Natural := 0;

         function Pixel_Seg_Clear (X0, Y0, X1, Y1 : I32) return Boolean is
            DX : constant I64 := I64 (X1) - I64 (X0);
            DY : constant I64 := I64 (Y1) - I64 (Y0);
            Steps : constant I64 := I64'Max (1, I64'Max (abs DX, 2 * abs DY));
            S : constant Segment := Make_Segment (X0, Y0, X1, Y1);
         begin
            if Actor_Radius < 0
              or else not In_Walk_Area (X0, Y0, Map_W, Map_H)
              or else not In_Walk_Area (X1, Y1, Map_W, Map_H)
              or else not Mask_Clear (S, I64 (Actor_Radius),
                                      Map_W, Map_H, Col_Addr, Col_Bytes, Is_Mask16)
            then
               return False;
            end if;
            for B of Blockers loop
               if B.Active and then B.Radius > 0
                 and then Hits_Circle (S, I64 (B.X), 2 * I64 (B.Y),
                                       I64 (Actor_Radius) + I64 (B.Radius), False)
               then
                  return False;
               end if;
            end loop;
            for K in 0 .. Steps loop
               if not Can_Stand_At
                 (I32 (I64 (X0) + DX * K / Steps), I32 (I64 (Y0) + DY * K / Steps),
                  Actor_Radius, Map_W, Map_H, Col_Addr, Col_Bytes, Is_Mask16, Blockers)
               then
                  return False;
               end if;
            end loop;
            return True;
         end Pixel_Seg_Clear;

         function Cell_Seg_Clear (X0, Y0, X1, Y1 : I16) return Boolean is
           (Pixel_Seg_Clear (I32 (X0) * 32 + 16, I32 (Y0) * 16 + 8,
                             I32 (X1) * 32 + 16, I32 (Y1) * 16 + 8));
      begin
         W.Hash_Tab := (others => -1);
         W.Heap_Pos := (others => -1);
         if not Pixel_Seg_Clear (Start_Px, Start_Py, I32 (SX16) * 32 + 16,
                                 I32 (SY16) * 16 + 8) then
            return;
         end if;
         W.State := (others => 0);
         W.Open_X (0) := SX16;
         W.Open_Y (0) := SY16;
         W.G_Score (0) := 0;
         W.F_Score (0) := Heuristic (SX16, SY16, GX16, GY16);
         W.Parent_Idx (0) := -1;
         W.State (0) := 1;
         Hash_Insert (W, 0);
         Heap_Push (W, Heap_Size, 0);

         for Iter in 1 .. Max_Nodes loop
            pragma Unreferenced (Iter);
            exit when Heap_Size = 0;
            Heap_Pop (W, Heap_Size, Best_Idx);

            if W.Open_X (Best_Idx) = GX16 and then W.Open_Y (Best_Idx) = GY16 then
               Goal_Node := Best_Idx;
               exit;
            end if;
            W.State (Best_Idx) := 2;

            for Dir in 0 .. 7 loop
               Step_Cost := (if Dir < 4 then 10 else 14);
               if I32 (W.Open_X (Best_Idx)) + I32 (DX_Arr (Dir)) not in I32 (I16'First) .. I32 (I16'Last)
                 or else I32 (W.Open_Y (Best_Idx)) + I32 (DY_Arr (Dir)) not in I32 (I16'First) .. I32 (I16'Last)
               then
                  goto Next_Cell;
               end if;
               NX := W.Open_X (Best_Idx) + DX_Arr (Dir);
               NY := W.Open_Y (Best_Idx) + DY_Arr (Dir);
               if Cell_Ok (I32 (NX), I32 (NY))
                 and then Cell_Seg_Clear (W.Open_X (Best_Idx), W.Open_Y (Best_Idx), NX, NY)
                 and then (Dir < 4 or else
                   (Cell_Ok (I32 (NX), I32 (W.Open_Y (Best_Idx)))
                    and then Cell_Ok (I32 (W.Open_X (Best_Idx)), I32 (NY))))
               then
                  Found_Slot := Hash_Find (W, NX, NY);
                  if Found_Slot >= 0 then
                     if W.State (Found_Slot) = 1 and then
                        W.G_Score (Best_Idx) + Step_Cost < W.G_Score (Found_Slot)
                     then
                        W.G_Score (Found_Slot) := W.G_Score (Best_Idx) + Step_Cost;
                        W.F_Score (Found_Slot) := W.G_Score (Found_Slot) +
                          Heuristic (NX, NY, GX16, GY16);
                        W.Parent_Idx (Found_Slot) := I16 (Best_Idx);
                        Heap_Decrease_Key (W, Found_Slot);
                     end if;
                  elsif Node_Count < Max_Nodes then
                     W.Open_X (Node_Count) := NX;
                     W.Open_Y (Node_Count) := NY;
                     W.G_Score (Node_Count) := W.G_Score (Best_Idx) + Step_Cost;
                     W.F_Score (Node_Count) := W.G_Score (Node_Count) +
                       Heuristic (NX, NY, GX16, GY16);
                     W.Parent_Idx (Node_Count) := I16 (Best_Idx);
                     W.State (Node_Count) := 1;
                     Hash_Insert (W, Node_Count);
                     Heap_Push (W, Heap_Size, Node_Count);
                     Node_Count := Node_Count + 1;
                  end if;
               end if;
               <<Next_Cell>>
               null;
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
               Out_Path.Path_Partial := Goal_Adjusted or else Anchor /= Rev_N - 1
                 or else Fwd_X (Rev_N - 1) /= GX16 or else Fwd_Y (Rev_N - 1) /= GY16
                 or else not Pixel_Seg_Clear (I32 (GX16) * 32 + 16, I32 (GY16) * 16 + 8,
                                              Goal_Px, Goal_Py);
            end;
         end if;
      end Run_Px_On_Work;
   begin
      Out_Path := (Count => 0, X => (others => 0), Y => (others => 0),
                   Found => False, Path_Partial => True);
      if Map_W = 0 or else Map_H = 0 or else Actor_Radius < 0
        or else Start_Px < 0 or else Start_Py < 0 or else Goal_Px < 0 or else Goal_Py < 0
        or else Start_Px >= I32 (Map_W) * 64 or else Goal_Px >= I32 (Map_W) * 64
        or else Start_Py >= I32 (Map_H) * 32 or else Goal_Py >= I32 (Map_H) * 32
        or else SGX > I32 (I16'Last) or else SGY > I32 (I16'Last)
        or else GGX > I32 (I16'Last) or else GGY > I32 (I16'Last)
      then return; end if;

      if not Cell_Ok (GGX, GGY) then
         Goal_Adjusted := True;
         for Step in 1 .. 24 loop
            Cur_GGX := GGX + I32 ((I64 (SGX) - I64 (GGX)) * I64 (Step) / 24);
            Cur_GGY := GGY + I32 ((I64 (SGY) - I64 (GGY)) * I64 (Step) / 24);
            if Cell_Ok (Cur_GGX, Cur_GGY) then Found_Cell := True; exit; end if;
         end loop;
         if not Found_Cell then return; end if;
      end if;

      if not Cell_Ok (SGX, SGY) then
         Found_Cell := False;
         for DY in -1 .. 1 loop
            for DX in -1 .. 1 loop
               if SGX + I32 (DX) <= I32 (I16'Last) and then SGY + I32 (DY) <= I32 (I16'Last)
                 and then Cell_Ok (SGX + I32 (DX), SGY + I32 (DY)) then
                  Cur_SGX := SGX + I32 (DX); Cur_SGY := SGY + I32 (DY);
                  Found_Cell := True; exit;
               end if;
            end loop;
            if Found_Cell then exit; end if;
         end loop;
         if not Found_Cell then return; end if;
      end if;

      if Work_Addr /= System.Null_Address then
         declare
            Arena_Work : Path_Workspace with Address => Work_Addr, Import => True;
         begin
            Run_Px_On_Work (Arena_Work);
         end;
      else
         declare
            Local_Work : Path_Workspace;
         begin
            Run_Px_On_Work (Local_Work);
         end;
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
      S : constant Segment := Make_Segment (X1, Y1, X2, Y2);
   begin
      if X1 < 0 or else Y1 < 0 or else X2 < 0 or else Y2 < 0
        or else I64 (X1) >= I64 (Map_W) * 64 or else I64 (X2) >= I64 (Map_W) * 64
        or else I64 (Y1) >= I64 (Map_H) * 32 or else I64 (Y2) >= I64 (Map_H) * 32
      then return False; end if;
      if not Mask_Clear (S, 0, Map_W, Map_H, Los_Addr, Los_Bytes, Is_Mask16) then
         return False;
      end if;
      if Blockers'Length = 0 then return True; end if;
      for B of Blockers loop
         if B.Active and then B.Blocks_Los and then B.Radius > 0
           and then not Circle_Contains (I64 (X1) - I64 (B.X), 2 * (I64 (Y1) - I64 (B.Y)), I64 (B.Radius), False)
           and then not Circle_Contains (I64 (X2) - I64 (B.X), 2 * (I64 (Y2) - I64 (B.Y)), I64 (B.Radius), False)
           and then Hits_Circle (S, I64 (B.X), 2 * I64 (B.Y), I64 (B.Radius), False)
         then return False; end if;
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
      Active_Los : Blocker_Arr;
      Active_Count : Natural := 0;
      function Cell_Visible (TX, TY : I32) return Boolean is
         Seg : constant Segment := Make_Segment (Hero_X, Hero_Y, TX, TY);
      begin
         if not Mask_Clear (Seg, 0, Map_W, Map_H, Los_Addr, Los_Bytes, Is_Mask16) then
            return False;
         end if;
         for K in 0 .. Active_Count - 1 loop
            declare
               B : Dynamic_Blocker renames Active_Los (K);
            begin
               if not Circle_Contains (I64 (Hero_X) - I64 (B.X), 2 * (I64 (Hero_Y) - I64 (B.Y)), I64 (B.Radius), False)
                 and then not Circle_Contains (I64 (TX) - I64 (B.X), 2 * (I64 (TY) - I64 (B.Y)), I64 (B.Radius), False)
                 and then Hits_Circle (Seg, I64 (B.X), 2 * I64 (B.Y), I64 (B.Radius), False)
               then
                  return False;
               end if;
            end;
         end loop;
         return True;
      end Cell_Visible;
   begin
      if Fog_Addr = System.Null_Address or else Tot = 0 or else Tot > Fog_Cap
        or else Tot - 1 > U64 (Storage_Offset'Last)
        or else Hero_X < 0 or else Hero_Y < 0
        or else I64 (Hero_X) >= I64 (Map_W) * 64 or else I64 (Hero_Y) >= I64 (Map_H) * 32
      then return; end if;
      declare
         Fog : Storage_Array (0 .. Storage_Offset (Tot - 1)) with Address => Fog_Addr, Import => True;
      begin
         for I in 0 .. Storage_Offset (Tot - 1) loop
            if Fog (I) = 2 then Fog (I) := 1; end if;
         end loop;
         for B of Blockers loop
            if B.Active and then B.Blocks_Los and then B.Radius > 0 then
               Active_Los (Active_Count) := B;
               Active_Count := Active_Count + 1;
            end if;
         end loop;
         SX0 := I32'Max (0, HCX - 18); SX1 := I32'Min (Fog_W - 1, HCX + 18);
         SY0 := I32'Max (0, HCY - 18); SY1 := I32'Min (Fog_H - 1, HCY + 18);
         for SY in SY0 .. SY1 loop
            for SX in SX0 .. SX1 loop
               TX := SX * 32 + 16; TY := SY * 16 + 8;
               DX := I64 (TX) - I64 (Hero_X); DY := 2 * (I64 (TY) - I64 (Hero_Y));
               if DX * DX + DY * DY <= 313_600
                 and then Cell_Visible (TX, TY)
               then
                  Fog (Storage_Offset (U64 (SY) * U64 (Fog_W) + U64 (SX))) := 2;
               end if;
            end loop;
         end loop;
         if HCX in 0 .. Fog_W - 1 and then HCY in 0 .. Fog_H - 1 then
            Fog (Storage_Offset (U64 (HCY) * U64 (Fog_W) + U64 (HCX))) := 2;
         end if;
      end;
   end Update_Fog_Of_War;

   function Get_Fog_Cell
     (Px, Py       : I32;
      Map_W, Map_H : U16;
      Fog_Addr     : System.Address;
      Fog_Cap      : U64) return U8
   is
      Fog_W : constant I32 := I32 (Map_W) * 2;
      Tot : constant U64 := U64 (Fog_W) * U64 (I32 (Map_H) * 2);
   begin
      if Px < 0 or else Py < 0 or else Map_W = 0 or else Map_H = 0 then return 0; end if;
      declare
         SX : constant I32 := Px / 32; SY : constant I32 := Py / 16;
      begin
         if SX >= Fog_W or else SY >= I32 (Map_H) * 2 then return 0; end if;
         if Fog_Addr = System.Null_Address or else Tot > Fog_Cap
           or else Tot - 1 > U64 (Storage_Offset'Last) then return 2; end if;
         declare
            Fog : Storage_Array (0 .. Storage_Offset (Tot - 1)) with Address => Fog_Addr, Import => True;
         begin
            return U8 (Fog (Storage_Offset (U64 (SY) * U64 (Fog_W) + U64 (SX))));
         end;
      end;
   end Get_Fog_Cell;

end SoA.Pathfinding;

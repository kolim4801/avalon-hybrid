with System;
with SoA.Types; use SoA.Types;

package SoA.Pathfinding is
   pragma Preelaborate;
   use type I32;

   Max_Waypoints : constant := 64;
   Max_Nodes     : constant := 1024;

   type Waypoint_Coords is array (0 .. Max_Waypoints - 1) of I16;

   type Door_Clear_Rect is record
      X0, Y0, X1, Y1 : I16 := 0;
      Valid : Boolean := False;
   end record;
   type Door_Clear_Arr is array (0 .. 63) of Door_Clear_Rect;
   Empty_Door_Clears : constant Door_Clear_Arr := (others => (0, 0, 0, 0, False));

   type Dynamic_Blocker is record
      X, Y       : I32 := 0;
      Radius     : I32 := 0;
      Blocks_Los : Boolean := False;
      Active     : Boolean := False;
   end record;
   type Blocker_Arr is array (0 .. 127) of Dynamic_Blocker;
   Empty_Blockers : constant Blocker_Arr := (others => (0, 0, 0, False, False));

   type Path_Result is record
      Count : U16 := 0;
      X     : Waypoint_Coords := (others => 0);
      Y     : Waypoint_Coords := (others => 0);
      Found : Boolean := False;
      --  Found means the waypoints are usable; a partial path ends short.
      Path_Partial : Boolean := False;
   end record;

   procedure Find_Path
     (Start_X   : I16;
      Start_Y   : I16;
      Goal_X    : I16;
      Goal_Y    : I16;
      Map_W     : U16;
      Map_H     : U16;
      Col_Addr  : System.Address;
      Col_Bytes : U64;
      Out_Path  : out Path_Result);

   procedure Find_Path
     (Start_X     : I16;
      Start_Y     : I16;
      Goal_X      : I16;
      Goal_Y      : I16;
      Map_W       : U16;
      Map_H       : U16;
      Col_Addr    : System.Address;
      Col_Bytes   : U64;
      Door_Clears : Door_Clear_Arr;
      Out_Path    : out Path_Result);

   procedure Smooth_Path
     (Map_W       : U16;
      Map_H       : U16;
      Col_Addr    : System.Address;
      Col_Bytes   : U64;
      Door_Clears : Door_Clear_Arr;
      Path        : in out Path_Result);

   function Can_Stand_At
     (Px, Py       : I32;
      Actor_Radius : I32;
      Map_W, Map_H : U16;
      Col_Addr     : System.Address;
      Col_Bytes    : U64;
      Is_Mask16    : Boolean;
      Blockers     : Blocker_Arr := Empty_Blockers;
      Cur_X        : I32 := -1;
      Cur_Y        : I32 := -1) return Boolean;

   --  Waypoints are 32-by-16 cell centers. On a complete path the last
   --  slot represents the exact input goal, encoded as its containing cell.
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
      Out_Path     : out Path_Result);

   function Has_Line_Of_Sight
     (X1, Y1, X2, Y2 : I32;
      Map_W, Map_H   : U16;
      Los_Addr       : System.Address;
      Los_Bytes      : U64;
      Is_Mask16      : Boolean;
      Blockers       : Blocker_Arr := Empty_Blockers) return Boolean;

   procedure Update_Fog_Of_War
     (Hero_X, Hero_Y : I32;
      Map_W, Map_H   : U16;
      Los_Addr       : System.Address;
      Los_Bytes      : U64;
      Is_Mask16      : Boolean;
      Blockers       : Blocker_Arr;
      Fog_Addr       : System.Address;
      Fog_Cap        : U64);

   function Get_Fog_Cell
     (Px, Py       : I32;
      Map_W, Map_H : U16;
      Fog_Addr     : System.Address;
      Fog_Cap      : U64) return U8;

end SoA.Pathfinding;

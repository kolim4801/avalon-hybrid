with System;
with SoA.Types; use SoA.Types;

package SoA.Pathfinding is
   pragma Preelaborate;

   Max_Waypoints : constant := 64;
   Max_Nodes     : constant := 512;

   type Waypoint_Coords is array (0 .. Max_Waypoints - 1) of I16;

   type Door_Clear_Rect is record
      X0, Y0, X1, Y1 : I16 := 0;
      Valid : Boolean := False;
   end record;
   type Door_Clear_Arr is array (0 .. 63) of Door_Clear_Rect;
   Empty_Door_Clears : constant Door_Clear_Arr := (others => (0, 0, 0, 0, False));

   type Path_Result is record
      Count : U16 := 0;
      X     : Waypoint_Coords := (others => 0);
      Y     : Waypoint_Coords := (others => 0);
      Found : Boolean := False;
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

end SoA.Pathfinding;

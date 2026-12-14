with System;
with SoA.Types; use SoA.Types;
with SoA.ABI;   use SoA.ABI;

package SoA.Animation is
   pragma Preelaborate;

   procedure Advance_Anim
     (Base        : System.Address;
      Pak_Size    : U64;
      Header      : Pak_Header;
      Asset_Id    : U32;
      Action      : U32;
      Dir         : U32;
      Tick_Accum  : in out U16;
      Cur_Frame   : in out U16;
      Trigger_Hit : out Boolean;
      Finished    : out Boolean);

end SoA.Animation;

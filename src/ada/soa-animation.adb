with Interfaces; use Interfaces;

package body SoA.Animation is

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
      Finished    : out Boolean)
   is
      Seq     : Pox_Anim_Seq;
      Pox     : Pox_Header;
      Ok      : Boolean;
      Mult    : U16;
      Start_Frame : U32;
      Last_Frame  : U32;
      Old_Frame   : constant U32 := U32 (Cur_Frame);
      Trig    : U16;
   begin
      Trigger_Hit := False;
      Finished    := False;
      Read_Pox_Anim_Seq (Base, Pak_Size, Header, Asset_Id, Action, Dir, Seq, Ok);
      if not Ok or else Seq.Frame_Count = 0 then
         Finished := True;
         return;
      end if;

      Start_Frame := U32 (Seq.Start_Idx);
      Last_Frame := Start_Frame + U32 (Seq.Frame_Count) - 1;
      if Last_Frame > U32 (U16'Last) then
         Finished := True;
         return;
      end if;

      Read_Pox_Header (Base, Pak_Size, Header, Asset_Id, Pox, Ok);
      Mult := (if Seq.Multiplier = 0 then 1 else U16 (Seq.Multiplier));

      if Old_Frame < Start_Frame or else Old_Frame > Last_Frame then
         Cur_Frame := Seq.Start_Idx;
         Tick_Accum := 0;
      elsif Tick_Accum >= Mult - 1 then
         Tick_Accum := 0;
         if Old_Frame < Last_Frame then
            Cur_Frame := U16 (Old_Frame + 1);
         elsif Seq.Tag = 1 then
            Cur_Frame := Seq.Start_Idx;
         else
            Finished := True;
         end if;
      else
         Tick_Accum := Tick_Accum + 1;
      end if;

      Trig := (case Action is
                 when 1 => Pox.Trigger_Attack,
                 when 2 => Pox.Trigger_Bow,
                 when 3 => Pox.Trigger_Cast,
                 when others => 0);
      if Ok and then Trig > 0 and then U32 (Cur_Frame) /= Old_Frame
        and then U32 (Cur_Frame) = Start_Frame + U32 (Trig)
      then
         Trigger_Hit := True;
      end if;
   end Advance_Anim;

end SoA.Animation;

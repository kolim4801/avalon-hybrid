package body SoA.Types is
   function Make_BStr (S : String) return BStr is
      R : BStr;
      N : constant Natural := (if S'Length <= 64 then S'Length else 64);
   begin
      R.Len := U16 (N);
      for I in 1 .. N loop
         R.Data (I) := S (S'First + (I - 1));
      end loop;
      return R;
   end Make_BStr;
end SoA.Types;

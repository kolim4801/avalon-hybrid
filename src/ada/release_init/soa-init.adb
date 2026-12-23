package body SoA.Init is
   Elaborated : Boolean := False;

   procedure Affixes_Elab
     with Import => True, Convention => C, External_Name => "soa__affixes___elabb";
   procedure World_Elab
     with Import => True, Convention => C, External_Name => "soa__world___elabb";

   procedure Soa_Init is
   begin
      if not Elaborated then
         Elaborated := True;
         Affixes_Elab;
         World_Elab;
      end if;
   end Soa_Init;

   procedure Soa_Final is
   begin
      null;
   end Soa_Final;
end SoA.Init;

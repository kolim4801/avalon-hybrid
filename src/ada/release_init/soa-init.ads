package SoA.Init is
   procedure Soa_Init
     with Export => True, Convention => C, External_Name => "soa_init";
   procedure Soa_Final
     with Export => True, Convention => C, External_Name => "soa_final";
end SoA.Init;

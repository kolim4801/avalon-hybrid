with System.Storage_Elements;

package body SoA.ABI is
   use System;
   use System.Storage_Elements;

   function Span_In_Bounds (Off, Len, Total : U64) return Boolean is
   begin
      return Off <= Total and then Len <= (Total - Off);
   end Span_In_Bounds;

   function Safe_Span
     (Base_Off, Stride, Idx, Elem_Len, Total : U64;
      Out_Off                                : out U64) return Boolean
   is
      Mul : U64;
   begin
      Out_Off := 0;
      if Base_Off > Total then
         return False;
      end if;
      if Stride /= 0 and then Idx > U64'Last / Stride then
         return False;
      end if;
      Mul := Idx * Stride;
      if Mul > Total - Base_Off then
         return False;
      end if;
      Out_Off := Base_Off + Mul;
      return Elem_Len <= Total - Out_Off;
   end Safe_Span;

   function Fnv1a64_CI (S : String) return U64 is
      H : U64 := 16#CBF2_9CE4_8422_2325#;
      P : constant U64 := 16#0000_0100_0000_01B3#;
      C : Character;
      B : U8;
   begin
      for I in S'Range loop
         C := S (I);
         B := Character'Pos (C);
         if B >= 65 and then B <= 90 then
            B := B + 32;
         elsif C = '\' then
            B := 47; -- '/'
         end if;
         H := H xor U64 (B);
         H := H * P;
      end loop;
      return H;
   end Fnv1a64_CI;

   procedure Read_Pak_Header
     (Base   : System.Address;
      Size   : U64;
      Header : out Pak_Header;
      Ok     : out Boolean)
   is
   begin
      if Base = System.Null_Address or else Size < 4096 then
         Ok := False;
         return;
      end if;
      declare
         Src : Pak_Header with Address => Base, Import => True;
      begin
         Header := Src;
      end;
      if Header.Magic (1) /= Character'Pos ('S')
        or else Header.Magic (2) /= Character'Pos ('O')
        or else Header.Magic (3) /= Character'Pos ('A')
        or else Header.Magic (4) /= Character'Pos ('P')
        or else Header.Magic (5) /= Character'Pos ('K')
        or else Header.Magic (6) /= Character'Pos ('0')
        or else Header.Magic (7) /= Character'Pos ('0')
        or else Header.Magic (8) /= Character'Pos ('1')
        or else Header.Version /= Pak_Version_1
        or else Header.Total_Size /= Size
      then
         Ok := False;
         return;
      end if;
      Ok := True;
   end Read_Pak_Header;

   procedure Read_Item_Record
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Rec : out Item_Record;
      Ok      : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Idx >= Header.Items_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Header.Items_Off, 192, U64 (Idx), 192, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Item_Record with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Rec := Src;
      end;
      Ok := True;
   end Read_Item_Record;

   procedure Read_Title_Record
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Rec : out Title_Record;
      Ok      : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Idx >= Header.Titles_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Header.Titles_Off, 64, U64 (Idx), 64, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Title_Record with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Rec := Src;
      end;
      Ok := True;
   end Read_Title_Record;

   procedure Read_Asset_Entry
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Ent : out Pak_Asset_Entry;
      Ok      : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Idx >= Header.Asset_Dir_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Header.Asset_Dir_Off, 40, U64 (Idx), 40, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pak_Asset_Entry with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Ent := Src;
      end;
      Ok := True;
   end Read_Asset_Entry;

   procedure Read_String
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Str_Id  : U32;
      Lang    : Lang_Kind;
      Out_Buf : out String;
      Out_Len : out Natural)
   is
      Tab_Off  : U64;
      Ent      : Pak_String_Entry;
      Rel_Off  : U32;
      Raw_Len  : U32;
      Pool_Off : U64;
      N        : Natural;
   begin
      Out_Len := 0;
      if Out_Buf'Length > 0 then
         Out_Buf := (others => ' ');
      end if;
      if Base = System.Null_Address or else Str_Id >= Header.String_Table_Count then
         return;
      end if;
      if not Safe_Span (Header.String_Table_Off, 16, U64 (Str_Id), 16, Size, Tab_Off) then return; end if;
      declare
         Src : Pak_String_Entry with Address => Base + Storage_Offset (Tab_Off), Import => True;
      begin
         Ent := Src;
      end;

      if Lang = Lang_DE and then Ent.De_Len > 0 then
         Rel_Off := Ent.De_Off;
         Raw_Len := Ent.De_Len;
      else
         Rel_Off := Ent.En_Off;
         Raw_Len := Ent.En_Len;
      end if;

      if not Span_In_Bounds (U64 (Rel_Off), U64 (Raw_Len), Header.String_Pool_Size) then
         Rel_Off := Ent.En_Off;
         Raw_Len := Ent.En_Len;
         if not Span_In_Bounds (U64 (Rel_Off), U64 (Raw_Len), Header.String_Pool_Size) then
            return;
         end if;
      end if;

      if not Safe_Span (Header.String_Pool_Off, 1, U64 (Rel_Off), U64 (Raw_Len), Size, Pool_Off) then return; end if;

      N := (if Natural (Raw_Len) <= Out_Buf'Length then Natural (Raw_Len) else Out_Buf'Length);
      if N > 0 then
         declare
            Bytes : Storage_Array (1 .. Storage_Offset (N))
              with Address => Base + Storage_Offset (Pool_Off), Import => True;
         begin
            for I in 1 .. N loop
               Out_Buf (Out_Buf'First + I - 1) := Character'Val (Bytes (Storage_Offset (I)));
            end loop;
         end;
      end if;
      Out_Len := N;
   end Read_String;

   procedure Read_Map_Cluster
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Map : out Pak_Map_Cluster;
      Ok      : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Idx >= Header.Maps_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Header.Maps_Off, 48, U64 (Idx), 48, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pak_Map_Cluster with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Map := Src;
      end;
      Ok := True;
   end Read_Map_Cluster;

   procedure Find_Map_By_Hash
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Hash    : U64;
      Out_Idx : out U32;
      Found   : out Boolean)
   is
      M  : Pak_Map_Cluster;
      Ok : Boolean;
   begin
      Out_Idx := 0;
      Found   := False;
      if Header.Maps_Count = 0 then
         return;
      end if;
      for I in 0 .. Header.Maps_Count - 1 loop
         Read_Map_Cluster (Base, Size, Header, I, M, Ok);
         exit when not Ok;
         if M.Key_Hash = Hash then
            Out_Idx := I;
            Found := True;
            return;
         end if;
      end loop;
   end Find_Map_By_Hash;

   procedure Find_Map_By_Hash32
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Hash32  : U32;
      Out_Idx : out U32;
      Found   : out Boolean)
   is
      M  : Pak_Map_Cluster;
      Ok : Boolean;
   begin
      Out_Idx := 0;
      Found   := False;
      if Hash32 = 0 or else Header.Maps_Count = 0 then
         return;
      end if;
      for I in 0 .. Header.Maps_Count - 1 loop
         Read_Map_Cluster (Base, Size, Header, I, M, Ok);
         exit when not Ok;
         if U32 (M.Key_Hash and 16#FFFF_FFFF#) = Hash32 then
            Out_Idx := I;
            Found := True;
            return;
         end if;
      end loop;
   end Find_Map_By_Hash32;

   procedure Read_Cnv_Entry
     (Base      : System.Address;
      Size      : U64;
      Header    : Pak_Header;
      Idx       : U32;
      Out_Entry : out Pak_Cnv_Entry;
      Ok        : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Idx >= Header.Cnv_Index_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Header.Cnv_Index_Off, 32, U64 (Idx), 32, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pak_Cnv_Entry with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Entry := Src;
      end;
      Ok := True;
   end Read_Cnv_Entry;

   procedure Find_Cnv_By_Name
     (Base      : System.Address;
      Size      : U64;
      Header    : Pak_Header;
      Name      : String;
      Out_Entry : out Pak_Cnv_Entry;
      Found     : out Boolean)
   is
      Target_Hash : constant U64 := Fnv1a64_CI (Name);
      E           : Pak_Cnv_Entry;
      Ok          : Boolean;
   begin
      Found := False;
      if Header.Cnv_Index_Count = 0 then
         return;
      end if;
      for I in 0 .. Header.Cnv_Index_Count - 1 loop
         Read_Cnv_Entry (Base, Size, Header, I, E, Ok);
         exit when not Ok;
         if E.Name_Hash = Target_Hash then
            Out_Entry := E;
            Found := True;
            return;
         end if;
      end loop;
   end Find_Cnv_By_Name;

   procedure Read_Cnv_Node
     (Base     : System.Address;
      Size     : U64;
      Entry_R  : Pak_Cnv_Entry;
      Node_Idx : U32;
      Out_Node : out Pak_Cnv_Node;
      Ok       : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Node_Idx >= Entry_R.Node_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (U64 (Entry_R.Node_Table_Off), 20, U64 (Node_Idx), 20, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pak_Cnv_Node with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Node := Src;
      end;
      Ok := True;
   end Read_Cnv_Node;

   procedure Read_Cnv_Instr
     (Base      : System.Address;
      Size      : U64;
      Entry_R   : Pak_Cnv_Entry;
      Instr_Idx : U32;
      Out_Instr : out Cnv_Instr;
      Ok        : out Boolean)
   is
      Off : U64;
   begin
      if Base = System.Null_Address or else Instr_Idx >= Entry_R.Bytecode_Count then
         Ok := False;
         return;
      end if;
      if not Safe_Span (U64 (Entry_R.Bytecode_Off), 4, U64 (Instr_Idx), 4, Size, Off) then
         Ok := False;
         return;
      end if;
      declare
         Src : Cnv_Instr with Address => Base + Storage_Offset (Off), Import => True;
      begin
         Out_Instr := Src;
      end;
      Ok := True;
   end Read_Cnv_Instr;

   procedure Read_Pox_Header
     (Base     : System.Address;
      Size     : U64;
      Header   : Pak_Header;
      Asset_Id : U32;
      Out_Pox  : out Pox_Header;
      Ok       : out Boolean)
   is
      Ent : Pak_Asset_Entry;
   begin
      Read_Asset_Entry (Base, Size, Header, Asset_Id, Ent, Ok);
      if not Ok or else U64 (Ent.Size) < 256 or else not Span_In_Bounds (Ent.Offset, U64 (Ent.Size), Size) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pox_Header with Address => Base + Storage_Offset (Ent.Offset), Import => True;
      begin
         Out_Pox := Src;
      end;
      Ok := (Out_Pox.Magic = Pox_Magic);
   end Read_Pox_Header;

   procedure Read_Pox_Anim_Seq
     (Base     : System.Address;
      Size     : U64;
      Header   : Pak_Header;
      Asset_Id : U32;
      Action   : U32;
      Dir      : U32;
      Out_Seq  : out Pox_Anim_Seq;
      Ok       : out Boolean)
   is
      Ent : Pak_Asset_Entry;
      Pox : Pox_Header;
      Off : U64;
   begin
      if Action >= 14 or else Dir >= 8 then
         Ok := False;
         return;
      end if;
      Read_Asset_Entry (Base, Size, Header, Asset_Id, Ent, Ok);
      if not Ok or else U64 (Ent.Size) < 256 or else not Span_In_Bounds (Ent.Offset, U64 (Ent.Size), Size) then
         Ok := False;
         return;
      end if;
      declare
         Src : Pox_Header with Address => Base + Storage_Offset (Ent.Offset), Import => True;
      begin
         Pox := Src;
      end;
      if Pox.Magic /= Pox_Magic then
         Ok := False;
         return;
      end if;
      if not Safe_Span (U64 (Pox.Action_Lut_Off), 8, U64 (Action) * 8 + U64 (Dir), 8, U64 (Ent.Size), Off) then
         Ok := False;
         return;
      end if;
      declare
         S : Pox_Anim_Seq with Address => Base + Storage_Offset (Ent.Offset + Off), Import => True;
      begin
         Out_Seq := S;
      end;
      Ok := True;
   end Read_Pox_Anim_Seq;

   procedure Read_Boot_Config
     (Static_Ptr : System.Address;
      Static_Cap : U64;
      Out_Cfg    : out SoA_Boot_Config;
      Has_Boot   : out Boolean)
   is
   begin
      Has_Boot := False;
      if Static_Ptr = System.Null_Address or else Static_Cap < 16 then
         return;
      end if;
      declare
         Src : SoA_Boot_Config with Address => Static_Ptr, Import => True;
      begin
         if Src.Magic = Boot_Config_Magic then
            Out_Cfg  := Src;
            Has_Boot := True;
         end if;
      end;
   end Read_Boot_Config;

end SoA.ABI;

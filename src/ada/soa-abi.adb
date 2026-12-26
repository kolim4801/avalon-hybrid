with System.Storage_Elements;

package body SoA.ABI is
   use System;
   use System.Storage_Elements;

   Pak_Header_Bytes : constant U64 := Pak_Header'Size / Storage_Unit;
   Pox_Header_Bytes : constant U64 := Pox_Header'Size / Storage_Unit;
   Pox_Seq_Bytes    : constant U64 := Pox_Anim_Seq'Size / Storage_Unit;
   Pox_Frame_Bytes  : constant U64 := 20;  --  SoaPoxFrameHeader
   Pox_Actions      : constant := 14;
   Pox_Directions   : constant := 8;

   function Span_In_Bounds (Off, Len, Total : U64) return Boolean is
   begin
      return Off <= Total and then Len <= (Total - Off);
   end Span_In_Bounds;

   function Valid_Address_Span
     (Base : Address; Off, Len : U64; Alignment : Integer_Address) return Boolean
   is
     (Base /= Null_Address
      and then Span_In_Bounds (Off, Len, U64 (Storage_Offset'Last))
      and then Span_In_Bounds (Off, Len, U64 (Integer_Address'Last - To_Integer (Base)))
      and then (To_Integer (Base) + Integer_Address (Off)) mod Alignment = 0);

   function Starts_In_Header (Off, Len : U64) return Boolean is
     (Len /= 0 and then Off < Pak_Header_Bytes);

   function Table_Fits (Off, Count, Stride, Total : U64) return Boolean is
     (not Starts_In_Header (Off, Count)
      and then Off <= Total
      and then Count <= (Total - Off) / Stride);

   --  Only byte views touch the potentially unaligned PAK data.
   generic
      type Record_Type is private;
   procedure Copy_Record (Source : Address; Value : out Record_Type);

   procedure Copy_Record (Source : Address; Value : out Record_Type) is
      Local : Record_Type;
      subtype Bytes is Storage_Array (1 .. Record_Type'Size / Storage_Unit);
      Src : constant Bytes with Address => Source, Import => True;
      Dst : Bytes with Address => Local'Address, Import => True;
   begin
      Dst := Src;
      Value := Local;
   end Copy_Record;

   procedure Copy_Pak_Header is new Copy_Record (Pak_Header);
   procedure Copy_Item_Record is new Copy_Record (Item_Record);
   procedure Copy_Title_Record is new Copy_Record (Title_Record);
   procedure Copy_Pak_Asset_Entry is new Copy_Record (Pak_Asset_Entry);
   procedure Copy_Pak_String_Entry is new Copy_Record (Pak_String_Entry);
   procedure Copy_Pak_Map_Cluster is new Copy_Record (Pak_Map_Cluster);
   procedure Copy_Pak_Cnv_Entry is new Copy_Record (Pak_Cnv_Entry);
   procedure Copy_Pak_Cnv_Node is new Copy_Record (Pak_Cnv_Node);
   procedure Copy_Cnv_Instr is new Copy_Record (Cnv_Instr);
   procedure Copy_Pox_Header is new Copy_Record (Pox_Header);
   procedure Copy_Pox_Anim_Seq is new Copy_Record (Pox_Anim_Seq);

   function Safe_Span
     (Base                                  : Address;
      Base_Off, Stride, Idx, Elem_Len, Total : U64;
      Out_Off                               : out U64) return Boolean
   is
      Mul : U64;
   begin
      Out_Off := 0;
      if Starts_In_Header (Base_Off, Elem_Len) or else Base_Off > Total then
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
      return Elem_Len <= Total - Out_Off
        and then Valid_Address_Span (Base, Out_Off, Elem_Len, 1);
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
      if Size < Pak_Header_Bytes
        or else not Valid_Address_Span (Base, 0, Size, 1)
      then
         Ok := False;
         return;
      end if;
      Copy_Pak_Header (Base, Header);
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
      Ok := Table_Fits (Header.Asset_Dir_Off, U64 (Header.Asset_Dir_Count), 40, Size)
        and then Table_Fits (Header.String_Table_Off, U64 (Header.String_Table_Count), 16, Size)
        and then Table_Fits (Header.String_Pool_Off, Header.String_Pool_Size, 1, Size)
        and then Table_Fits (Header.Items_Off, U64 (Header.Items_Count), 192, Size)
        and then Table_Fits (Header.Titles_Off, U64 (Header.Titles_Count), 64, Size)
        and then Table_Fits (Header.Xref_Off, U64 (Header.Xref_Count), 48, Size)
        and then Table_Fits (Header.Maps_Off, U64 (Header.Maps_Count), 48, Size)
        and then Table_Fits (Header.Cnv_Index_Off, U64 (Header.Cnv_Index_Count), 32, Size)
        and then Table_Fits (Header.Quests_Off, U64 (Header.Quests_Count), 16, Size)
        and then Table_Fits (Header.Symbols_Off, U64 (Header.Symbols_Count), 16, Size)
        and then Table_Fits (Header.Mods_Off, U64 (Header.Mod_Count_Tbl), 24, Size)
        and then Table_Fits (Header.Bridges_Off, U64 (Header.Bridges_Count), 24, Size);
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
      if not Safe_Span (Base, Header.Items_Off, 192, U64 (Idx), 192, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Item_Record (Base + Storage_Offset (Off), Out_Rec);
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
      if not Safe_Span (Base, Header.Titles_Off, 64, U64 (Idx), 64, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Title_Record (Base + Storage_Offset (Off), Out_Rec);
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
      if not Safe_Span (Base, Header.Asset_Dir_Off, 40, U64 (Idx), 40, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Pak_Asset_Entry (Base + Storage_Offset (Off), Out_Ent);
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
      Raw_Len  : U32;
      Pool_Off : U64;
      N        : Natural;

      function Pool_String_Fits (Off, Len : U32) return Boolean is
         Bytes : constant U64 := U64 (Len) + 1;
      begin
         if not Span_In_Bounds (U64 (Off), Bytes, Header.String_Pool_Size)
           or else not Safe_Span (Base, Header.String_Pool_Off, 1, U64 (Off), Bytes,
                                  Size, Pool_Off)
         then
            return False;
         end if;
         declare
            Terminator : Storage_Element
              with Address => Base + Storage_Offset (Pool_Off + U64 (Len)), Import => True;
         begin
            return Terminator = 0;
         end;
      end Pool_String_Fits;
   begin
      Out_Len := 0;
      if Out_Buf'Length > 0 then
         Out_Buf := (others => ' ');
      end if;
      if Base = System.Null_Address or else Str_Id >= Header.String_Table_Count then
         return;
      end if;
      if not Safe_Span (Base, Header.String_Table_Off, 16, U64 (Str_Id), 16, Size,
                        Tab_Off)
      then
         return;
      end if;
      Copy_Pak_String_Entry (Base + Storage_Offset (Tab_Off), Ent);

      if not Table_Fits (Header.String_Pool_Off, Header.String_Pool_Size, 1, Size) then
         return;
      end if;

      if Lang = Lang_DE and then Ent.De_Len > 0
        and then Pool_String_Fits (Ent.De_Off, Ent.De_Len)
      then
         Raw_Len := Ent.De_Len;
      else
         if not Pool_String_Fits (Ent.En_Off, Ent.En_Len) then
            return;
         end if;
         Raw_Len := Ent.En_Len;
      end if;

      N := Natural (U64'Min (U64 (Raw_Len), U64 (Out_Buf'Length)));
      if N > 0 then
         declare
            Bytes : Storage_Array (1 .. Storage_Offset (N))
              with Address => Base + Storage_Offset (Pool_Off), Import => True;
         begin
            for I in 1 .. N loop
               Out_Buf (Out_Buf'First + (I - 1)) := Character'Val (Bytes (Storage_Offset (I)));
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
      if not Safe_Span (Base, Header.Maps_Off, 48, U64 (Idx), 48, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Pak_Map_Cluster (Base + Storage_Offset (Off), Out_Map);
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

   function Cnv_Fits (Base : Address; Size : U64; E : Pak_Cnv_Entry) return Boolean is
     (Valid_Address_Span (Base, 0, Size, 1)
      and then Table_Fits (U64 (E.Node_Table_Off), U64 (E.Node_Count), 20, Size)
      and then Table_Fits (U64 (E.Bytecode_Off), U64 (E.Bytecode_Count), 4, Size));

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
      if not Safe_Span (Base, Header.Cnv_Index_Off, 32, U64 (Idx), 32, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Pak_Cnv_Entry (Base + Storage_Offset (Off), Out_Entry);
      Ok := Cnv_Fits (Base, Size, Out_Entry);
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
      if Node_Idx >= Entry_R.Node_Count or else not Cnv_Fits (Base, Size, Entry_R) then
         Ok := False;
         return;
      end if;
      if not Safe_Span (Base, U64 (Entry_R.Node_Table_Off), 20, U64 (Node_Idx), 20, Size,
                        Off)
      then
         Ok := False;
         return;
      end if;
      Copy_Pak_Cnv_Node (Base + Storage_Offset (Off), Out_Node);
      Ok := Span_In_Bounds (U64 (Out_Node.Instr_Start), U64 (Out_Node.Instr_Count),
                            U64 (Entry_R.Bytecode_Count));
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
      if not Safe_Span (Base, U64 (Entry_R.Bytecode_Off), 4, U64 (Instr_Idx), 4, Size, Off) then
         Ok := False;
         return;
      end if;
      Copy_Cnv_Instr (Base + Storage_Offset (Off), Out_Instr);
      Ok := True;
   end Read_Cnv_Instr;

   procedure Read_Pox_Asset
     (Base     : System.Address;
      Size     : U64;
      Header   : Pak_Header;
      Asset_Id : U32;
      Ent      : out Pak_Asset_Entry;
      Out_Pox  : out Pox_Header;
      Ok       : out Boolean)
   is
   begin
      Read_Asset_Entry (Base, Size, Header, Asset_Id, Ent, Ok);
      if not Ok or else U64 (Ent.Size) < Pox_Header_Bytes or else Ent.Offset < Pak_Header_Bytes
        or else not Span_In_Bounds (Ent.Offset, U64 (Ent.Size), Size)
        or else not Valid_Address_Span (Base, Ent.Offset, U64 (Ent.Size), 1)
      then
         Ok := False;
         return;
      end if;
      Copy_Pox_Header (Base + Storage_Offset (Ent.Offset), Out_Pox);
      Ok := Out_Pox.Magic = Pox_Magic
        and then (Out_Pox.Frame_Count > 0 or else Out_Pox.Naked_Asset_Id /= Invalid_Asset_Id)
        and then (Out_Pox.Frame_Count = 0
                  or else (U64 (Out_Pox.Frames_Off) >= Pox_Header_Bytes
                           and then Span_In_Bounds
                             (U64 (Out_Pox.Frames_Off),
                              U64 (Out_Pox.Frame_Count) * Pox_Frame_Bytes,
                              U64 (Ent.Size))));
   end Read_Pox_Asset;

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
      Read_Pox_Asset (Base, Size, Header, Asset_Id, Ent, Out_Pox, Ok);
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
      if Action >= Pox_Actions or else Dir >= Pox_Directions then
         Ok := False;
         return;
      end if;
      Read_Pox_Asset (Base, Size, Header, Asset_Id, Ent, Pox, Ok);
      if not Ok or else U64 (Pox.Action_Lut_Off) < Pox_Header_Bytes
        or else not Span_In_Bounds (U64 (Pox.Action_Lut_Off),
                                    Pox_Actions * Pox_Directions * Pox_Seq_Bytes, U64 (Ent.Size))
      then
         Ok := False;
         return;
      end if;
      Off := Ent.Offset + U64 (Pox.Action_Lut_Off)
        + (U64 (Action) * Pox_Directions + U64 (Dir)) * Pox_Seq_Bytes;
      if not Valid_Address_Span (Base, Off, Pox_Seq_Bytes, 1) then
         Ok := False;
         return;
      end if;
      Copy_Pox_Anim_Seq (Base + Storage_Offset (Off), Out_Seq);
      declare
         Effective_Frame_Count : U16 := Pox.Frame_Count;
         Naked_Ent             : Pak_Asset_Entry;
         Naked_Pox             : Pox_Header;
         Naked_Ok              : Boolean;
      begin
         if Pox.Naked_Asset_Id /= Invalid_Asset_Id and then Pox.Naked_Asset_Id /= Asset_Id then
            Read_Pox_Asset (Base, Size, Header, Pox.Naked_Asset_Id,
                            Naked_Ent, Naked_Pox, Naked_Ok);
            if Naked_Ok then
               Effective_Frame_Count := U16'Max (Pox.Frame_Count, Naked_Pox.Frame_Count);
            end if;
         end if;
         Ok := Out_Seq.Frame_Count = 0
           or else (Out_Seq.Start_Idx < Effective_Frame_Count
                    and then Out_Seq.Frame_Count <= Effective_Frame_Count - Out_Seq.Start_Idx);
      end;
   end Read_Pox_Anim_Seq;

   procedure Read_Boot_Config
     (Static_Ptr : System.Address;
      Static_Cap : U64;
      Out_Cfg    : out SoA_Boot_Config;
      Has_Boot   : out Boolean)
   is
   begin
      Has_Boot := False;
      if Static_Cap < 16 or else not Valid_Address_Span (Static_Ptr, 0, 16, SoA_Boot_Config'Alignment) then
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

with Interfaces; use Interfaces;
package body SoA.Cnv_VM is

   Op_Rsp_Begin         : constant U8 := 3;
   Op_Rsp_Cond_All_Ttl  : constant U8 := 4;
   Op_Rsp_Cond_One_Ttl  : constant U8 := 5;
   Op_Rsp_Cond_Chapter  : constant U8 := 9;
   Op_Rsp_Text          : constant U8 := 10;
   Op_Add_Title         : constant U8 := 12;
   Op_Remove_Title      : constant U8 := 13;
   Op_Give_Item         : constant U8 := 14;
   Op_Take_Item         : constant U8 := 15;
   Op_Load_Map          : constant U8 := 23;
   Op_Add_Quest         : constant U8 := 24;
   Op_Remove_Quest      : constant U8 := 25;
   Op_Merchant          : constant U8 := 27;
   Op_Train             : constant U8 := 28;
   Op_Add_Party         : constant U8 := 29;
   Op_Remove_Party      : constant U8 := 30;
   Op_Show_Msg          : constant U8 := 31;
   Op_Bridge_Imprison   : constant U8 := 33;
   Op_Chronicle_Enter   : constant U8 := 34;
   Op_Chronicle_Exit    : constant U8 := 35;
   Op_Class_Switch      : constant U8 := 36;
   Op_Rsp_Cond_Neg      : constant U8 := 37;
   Op_Rsp_Next_Node     : constant U8 := 38;

   procedure Add_Owned_Title (VM : in out Cnv_VM_State; Id : U32) is
   begin
      if Id < 4096 then
         VM.Owned_Titles (Natural (Id / 8)) :=
           VM.Owned_Titles (Natural (Id / 8)) or Shift_Left (U8'(1), Natural (Id mod 8));
      end if;
   end Add_Owned_Title;

   procedure Run_Script_Op (VM : in out Cnv_VM_State; Ins : Cnv_Instr) is
      V24 : constant U32 := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
   begin
      case Ins.Op is
         when Op_Add_Title       =>
            VM.Title_Added := V24;
            Add_Owned_Title (VM, V24);
         when Op_Remove_Title    =>
            VM.Title_Removed := V24;
            if V24 < 4096 then
               VM.Owned_Titles (Natural (V24 / 8)) :=
                 VM.Owned_Titles (Natural (V24 / 8)) and
                   not Shift_Left (U8'(1), Natural (V24 mod 8));
            end if;
         when Op_Give_Item       => VM.Gave_Item := U32 (Ins.Arg_Val);
         when Op_Take_Item       => VM.Took_Item := U32 (Ins.Arg_Val);
         when Op_Load_Map        => VM.Pending_Map_Str_Id := V24;
         when Op_Add_Quest       => VM.Quest_Added := V24;
         when Op_Remove_Quest    => VM.Quest_Removed := V24;
         when Op_Merchant        => VM.Open_Merchant := True;
         when Op_Train           => VM.Open_Train := True;
         when Op_Show_Msg        => VM.Show_Msg_Str_Id := V24;
         when Op_Add_Party       =>
            VM.Party_Joined := True;
            VM.Party_Removed := False;
         when Op_Remove_Party    =>
            VM.Party_Joined := False;
            VM.Party_Removed := True;
         when Op_Bridge_Imprison => VM.Bridge_Imprisoned := True;
         when Op_Chronicle_Enter => VM.Chronicle_Enter := True;
         when Op_Chronicle_Exit  => VM.Chronicle_Exit := True;
         when Op_Class_Switch    => VM.Class_Switched := True;
         when others             => null;
      end case;
   end Run_Script_Op;

   procedure Enter_Node
     (Base         : System.Address;
      Size         : U64;
      VM           : in out Cnv_VM_State;
      Node_Idx     : U32;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Depth        : Natural;
      Ok           : out Boolean)
   is
      Node         : Pak_Cnv_Node;
      Ins          : Cnv_Instr;
      Inst_Ok      : Boolean;
      In_Rsp       : Boolean := False;
      Cond_Ok      : Boolean := True;
      One_Seen     : Boolean := False;
      One_Match    : Boolean := False;
      Next_Neg     : Boolean := False;
      Rsp_Text     : U32 := 0;
      Tid24        : U32;
      Cond_Val      : Boolean;
      Slot          : Natural;
      Cur_Rsp_Start : U32 := 0;
   begin
      Ok := False;
      if Depth > 8 or else Node_Idx >= VM.Entry_Rec.Node_Count then
         VM.Active := False;
         return;
      end if;

      Read_Cnv_Node (Base, Size, VM.Entry_Rec, Node_Idx, Node, Inst_Ok);
      if not Inst_Ok then
         VM.Active := False;
         return;
      end if;

      VM.Cur_Node_Idx := Node_Idx;
      VM.Say_Str_Id   := Node.Say_Str_Id;
      VM.Choice_Count := 0;
      VM.Choice_Text_Ids   := (others => 0);
      VM.Choice_Next_Nodes := (others => 16#FFFF#);
      VM.Last_Choice_Start := (others => 16#FFFF_FFFF#);

      if Node.Instr_Count > 0 then
         for K in 0 .. Node.Instr_Count - 1 loop
            Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + K, Ins, Inst_Ok);
            exit when not Inst_Ok;

            if Ins.Op = Op_Rsp_Begin then
               Cur_Rsp_Start := K;
               In_Rsp    := True;
               Cond_Ok   := True;
               One_Seen  := False;
               One_Match := False;
               Next_Neg  := False;
               Rsp_Text  := 0;
            elsif In_Rsp then
               case Ins.Op is
                  when Op_Rsp_Cond_Neg =>
                     Next_Neg := True;
                  when Op_Rsp_Cond_All_Ttl =>
                     Tid24 := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
                     Cond_Val := (Has_Title_Id /= 0 and then Tid24 = Has_Title_Id)
                       or else (Tid24 < 4096 and then
                         (VM.Owned_Titles (Natural (Tid24 / 8)) and
                            Shift_Left (U8'(1), Natural (Tid24 mod 8))) /= 0);
                     if Next_Neg then
                        Cond_Val := not Cond_Val;
                     end if;
                     Next_Neg := False;
                     if not Cond_Val then
                        Cond_Ok := False;
                     end if;
                  when Op_Rsp_Cond_One_Ttl =>
                     Tid24 := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
                     Cond_Val := (Has_Title_Id /= 0 and then Tid24 = Has_Title_Id)
                       or else (Tid24 < 4096 and then
                         (VM.Owned_Titles (Natural (Tid24 / 8)) and
                            Shift_Left (U8'(1), Natural (Tid24 mod 8))) /= 0);
                     if Next_Neg then
                        Cond_Val := not Cond_Val;
                     end if;
                     Next_Neg := False;
                     One_Seen := True;
                     if Cond_Val then
                        One_Match := True;
                     end if;
                  when Op_Rsp_Cond_Chapter =>
                     if Ins.Arg_Val > Chapter_Id then
                        Cond_Ok := False;
                     end if;
                  when Op_Rsp_Text =>
                     Rsp_Text := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
                  when Op_Rsp_Next_Node =>
                     if One_Seen and then not One_Match then
                        Cond_Ok := False;
                     end if;
                     if Node_Idx = 0 and then Node.Say_Str_Id = 0 and then Rsp_Text = 0 then
                        if Cond_Ok and then U32 (Ins.Arg_Val) < VM.Entry_Rec.Node_Count and then Ins.Arg_Val /= 0 then
                           Enter_Node (Base, Size, VM, U32 (Ins.Arg_Val), Chapter_Id, Has_Title_Id, Depth + 1, Ok);
                           return;
                        end if;
                     elsif Cond_Ok and then VM.Choice_Count < Max_Choices then
                        Slot := Natural (VM.Choice_Count);
                        VM.Choice_Text_Ids (Slot) := Rsp_Text;
                        VM.Choice_Next_Nodes (Slot) := U32 (Ins.Arg_Val);
                        VM.Last_Choice_Start (Slot) := Cur_Rsp_Start;
                        VM.Choice_Count := VM.Choice_Count + 1;
                     end if;
                     In_Rsp := False;
                  when others =>
                     null;
               end case;
            else
               Run_Script_Op (VM, Ins);
            end if;
         end loop;
      end if;

      if VM.Choice_Count = 0 and then Node.Rsp_Default_Str_Id /= 0 then
         VM.Choice_Count := 1;
         VM.Choice_Text_Ids (0) := Node.Rsp_Default_Str_Id;
         VM.Choice_Next_Nodes (0) := 16#FFFF#;
      end if;

      VM.Active := True;
      Ok := True;
   end Enter_Node;

   procedure Open_Conversation
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Name     : String;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean)
   is
   begin
      Open_Conversation_With_Titles
        (Base, Size, Header, Cnv_Name, VM, Chapter_Id, Has_Title_Id,
         (others => 0), Ok);
   end Open_Conversation;

   procedure Open_Conversation_With_Titles
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Name     : String;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Owned_Titles : Title_Bitset;
      Ok           : out Boolean)
   is
      Ent   : Pak_Cnv_Entry;
      Found : Boolean;
   begin
      VM := (others => <>);
      VM.Owned_Titles := Owned_Titles;
      if Has_Title_Id /= 0 then
         Add_Owned_Title (VM, Has_Title_Id);
      end if;
      Ok := False;
      Find_Cnv_By_Name (Base, Size, Header, Cnv_Name, Ent, Found);
      if not Found or else Ent.Node_Count = 0 then
         return;
      end if;
      VM.Entry_Rec := Ent;
      Enter_Node (Base, Size, VM, 0, Chapter_Id, Has_Title_Id, 0, Ok);
   end Open_Conversation_With_Titles;

   procedure Open_Conversation_By_Id
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Id       : U32;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean)
   is
   begin
      Open_Conversation_By_Id_With_Titles
        (Base, Size, Header, Cnv_Id, VM, Chapter_Id, Has_Title_Id,
         (others => 0), Ok);
   end Open_Conversation_By_Id;

   procedure Open_Conversation_By_Id_With_Titles
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Id       : U32;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Owned_Titles : Title_Bitset;
      Ok           : out Boolean)
   is
      Ent     : Pak_Cnv_Entry;
      Found   : Boolean;
   begin
      VM := (others => <>);
      VM.Owned_Titles := Owned_Titles;
      if Has_Title_Id /= 0 then
         Add_Owned_Title (VM, Has_Title_Id);
      end if;
      Ok := False;
      if Cnv_Id >= Header.Cnv_Index_Count then
         return;
      end if;
      Read_Cnv_Entry (Base, Size, Header, Cnv_Id, Ent, Found);
      if not Found or else Ent.Node_Count = 0 then
         return;
      end if;
      VM.Entry_Rec := Ent;
      Enter_Node (Base, Size, VM, 0, Chapter_Id, Has_Title_Id, 0, Ok);
   end Open_Conversation_By_Id_With_Titles;

   procedure Select_Choice
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      VM           : in out Cnv_VM_State;
      Choice_Idx   : U8;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean)
   is
      pragma Unreferenced (Header);
      Next_Node : U32;
      Node      : Pak_Cnv_Node;
      Ins       : Cnv_Instr;
      Inst_Ok   : Boolean;
      Start_K   : U32;
   begin
      Ok := False;
      if Has_Title_Id /= 0 then
         Add_Owned_Title (VM, Has_Title_Id);
      end if;
      if not VM.Active or else Choice_Idx >= VM.Choice_Count then
         return;
      end if;

      --  Execute scripts attached only to the chosen condition-passing response
      Start_K := VM.Last_Choice_Start (Natural (Choice_Idx));
      Read_Cnv_Node (Base, Size, VM.Entry_Rec, VM.Cur_Node_Idx, Node, Inst_Ok);
      if Inst_Ok and then Start_K /= 16#FFFF_FFFF# and then Start_K < Node.Instr_Count then
         Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + Start_K, Ins, Inst_Ok);
         if Inst_Ok and then Ins.Op = Op_Rsp_Begin and then Start_K + 1 < Node.Instr_Count then
            for K in Start_K + 1 .. Node.Instr_Count - 1 loop
               Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + K, Ins, Inst_Ok);
               exit when not Inst_Ok or else Ins.Op = Op_Rsp_Begin;
               Run_Script_Op (VM, Ins);
               exit when Ins.Op = Op_Rsp_Next_Node;
            end loop;
         end if;
      end if;

      Next_Node := VM.Choice_Next_Nodes (Natural (Choice_Idx));
      if Next_Node = 16#FFFF# or else Next_Node >= VM.Entry_Rec.Node_Count then
         VM.Active := False;
         Ok := True;
         return;
      end if;

      Enter_Node (Base, Size, VM, Next_Node, Chapter_Id, Has_Title_Id, 0, Ok);
   end Select_Choice;

   procedure Select_Choice_With_Titles
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      VM           : in out Cnv_VM_State;
      Choice_Idx   : U8;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Owned_Titles : Title_Bitset;
      Ok           : out Boolean)
   is
   begin
      VM.Owned_Titles := Owned_Titles;
      Select_Choice (Base, Size, Header, VM, Choice_Idx, Chapter_Id,
                     Has_Title_Id, Ok);
   end Select_Choice_With_Titles;

   procedure Render_Node_Text
     (Base        : System.Address;
      Size        : U64;
      Header      : Pak_Header;
      VM          : Cnv_VM_State;
      Lang        : Lang_Kind;
      Out_Say     : out String;
      Out_Say_Len : out Natural;
      Out_C0      : out String;
      Out_C0_Len  : out Natural)
   is
   begin
      Out_Say_Len := 0;
      Out_C0_Len  := 0;
      if not VM.Active then
         if Out_Say'Length > 0 then
            Out_Say := (others => ' ');
         end if;
         if Out_C0'Length > 0 then
            Out_C0 := (others => ' ');
         end if;
         return;
      end if;
      Read_String (Base, Size, Header, VM.Say_Str_Id, Lang, Out_Say, Out_Say_Len);
      if VM.Choice_Count > 0 then
         Read_String (Base, Size, Header, VM.Choice_Text_Ids (0), Lang, Out_C0, Out_C0_Len);
      elsif Out_C0'Length > 0 then
         Out_C0 := (others => ' ');
      end if;
   end Render_Node_Text;

end SoA.Cnv_VM;

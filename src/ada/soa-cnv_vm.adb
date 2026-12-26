with Interfaces; use Interfaces;
package body SoA.Cnv_VM is

   Op_Rsp_Begin         : constant U8 := 3;
   Op_Rsp_Cond_All_Ttl  : constant U8 := 4;
   Op_Rsp_Cond_One_Ttl  : constant U8 := 5;
   Op_Rsp_Cond_Stat     : constant U8 := 6;
   Op_Rsp_Cond_Item     : constant U8 := 7;
   Op_Rsp_Cond_Worn     : constant U8 := 8;
   Op_Rsp_Cond_Chapter  : constant U8 := 9;
   Op_Rsp_Text          : constant U8 := 10;
   Op_Add_Title         : constant U8 := 12;
   Op_Remove_Title      : constant U8 := 13;
   Op_Give_Item         : constant U8 := 14;
   Op_Take_Item         : constant U8 := 15;
   Op_Remove_Item       : constant U8 := 16;
   Op_If_Title          : constant U8 := 17;
   Op_If_Not_Title      : constant U8 := 18;
   Op_If_Item           : constant U8 := 19;
   Op_If_Not_Item       : constant U8 := 20;
   Op_Endif             : constant U8 := 21;
   Op_Else              : constant U8 := 22;
   Op_Load_Map          : constant U8 := 23;
   Op_Add_Quest         : constant U8 := 24;
   Op_Remove_Quest      : constant U8 := 25;
   Op_Adventure         : constant U8 := 26;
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

   function Operand (Ins : Cnv_Instr) return U32 is
     (U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536);

   function Has_Item
     (VM : Cnv_VM_State; Conditions : Condition_State; Id : U16;
      Worn_Only : Boolean := False) return Boolean
   is
      Worn_Count : Natural := 0;
      Bag_Count  : Natural := 0;
   begin
      if Id = Invalid_Idx_U16 then return False; end if;
      for Item of Conditions.Worn loop
         if Item = Id then Worn_Count := Worn_Count + 1; end if;
      end loop;
      for Item of Conditions.Backpack loop
         if Item = Id then Bag_Count := Bag_Count + 1; end if;
      end loop;
      for K in 0 .. Natural (VM.Queued_Action_Count) - 1 loop
         declare
            Ins : Cnv_Instr renames VM.Queued_Actions (K);
         begin
            if Ins.Arg_Val = Id then
               if Ins.Op = Op_Give_Item then
                  Bag_Count := Bag_Count + 1;
               elsif Ins.Op in Op_Take_Item | Op_Remove_Item then
                  if Bag_Count > 0 then
                     Bag_Count := Bag_Count - 1;
                  elsif Worn_Count > 0 then
                     Worn_Count := Worn_Count - 1;
                  end if;
               end if;
            end if;
         end;
      end loop;
      return (if Worn_Only then Worn_Count > 0 else Worn_Count + Bag_Count > 0);
   end Has_Item;

   function Owns_Title (VM : Cnv_VM_State; Id : U32) return Boolean is
     (if Id < 4096 then
         (VM.Owned_Titles (Natural (Id / 8)) and Shift_Left (U8'(1), Natural (Id mod 8))) /= 0
      else (for some Extra of VM.Extra_Added => Extra = Id));

   procedure Set_Owned_Title (VM : in out Cnv_VM_State; Id : U32; Owned : Boolean) is
   begin
      if Id < 4096 then
         declare
            Bits : U8 renames VM.Owned_Titles (Natural (Id / 8));
            Mask : constant U8 := Shift_Left (U8'(1), Natural (Id mod 8));
         begin
            Bits := (if Owned then Bits or Mask else Bits and not Mask);
         end;
      elsif Owned then
         if not Owns_Title (VM, Id) then
            for Extra of VM.Extra_Added loop
               if Extra = 0 then
                  Extra := Id;
                  return;
               end if;
            end loop;
            VM.Capacity_Exceeded := True;
         end if;
      else
         for Extra of VM.Extra_Added loop
            if Extra = Id then
               Extra := 0;
               exit;
            end if;
         end loop;
      end if;
   end Set_Owned_Title;

   type Response_Condition is record
      All_Match : Boolean := True;
      One_Seen  : Boolean := False;
      One_Match : Boolean := False;
      Negate    : Boolean := False;
   end record;

   procedure Eval_Cond
     (VM : Cnv_VM_State; Conditions : Condition_State; Chapter_Id : U16;
      Ins : Cnv_Instr; R : in out Response_Condition)
   is
      Match, One : Boolean := False;
      V, Limit : I32;
      Stat : constant Natural := Natural (Ins.Arg_Type mod 128);
   begin
      case Ins.Op is
         when Op_Rsp_Cond_Neg => R.Negate := True; return;
         when Op_Rsp_Cond_All_Ttl | Op_Rsp_Cond_One_Ttl =>
            Match := Owns_Title (VM, Operand (Ins));
            One := Ins.Op = Op_Rsp_Cond_One_Ttl;
         when Op_Rsp_Cond_Chapter =>
            Match := Ins.Arg_Val <= Chapter_Id;
            One := Ins.Arg_Type = 1;
         when Op_Rsp_Cond_Item | Op_Rsp_Cond_Worn =>
            Match := Has_Item (VM, Conditions, Ins.Arg_Val, Ins.Op = Op_Rsp_Cond_Worn);
            One := Ins.Arg_Type = 1;
         when Op_Rsp_Cond_Stat =>
            One := Ins.Arg_Type >= 128 and then Ins.Arg_Type /= 255;
            if Stat in 126 .. 127 then
               Match := Conditions.In_Party;
            elsif Stat in Conditions.Stats'Range then
               V := Conditions.Stats (Stat);
               Limit := I32 (Ins.Arg_Val mod 4096);
               if Limit >= 2048 then Limit := Limit - 4096; end if;
               Match := (case Ins.Arg_Val / 4096 is
                            when 1 => V > Limit,
                            when 2 => V < Limit,
                            when 3 => V = Limit,
                            when 4 => V >= Limit,
                            when 5 => V <= Limit,
                            when others => False);
            end if;
         when others => return;
      end case;
      Match := Match xor R.Negate;
      R.Negate := False;
      if One then
         R.One_Seen := True;
         R.One_Match := R.One_Match or Match;
      else
         R.All_Match := R.All_Match and Match;
      end if;
   end Eval_Cond;

   procedure Clear_Actions (VM : in out Cnv_VM_State) is
   begin
      VM.Quest_Added        := 0;
      VM.Quest_Removed      := 0;
      VM.Title_Added        := 0;
      VM.Title_Removed      := 0;
      VM.Open_Merchant      := False;
      VM.Open_Train         := False;
      VM.Show_Msg_Str_Id    := 0;
      VM.Gave_Item          := 0;
      VM.Took_Item          := 0;
      VM.Pending_Map_Str_Id := 0;
      VM.Class_Switched     := False;
      VM.Party_Joined       := False;
      VM.Party_Removed      := False;
      VM.Bridge_Imprisoned  := False;
      VM.Chronicle_Enter    := False;
      VM.Chronicle_Exit     := False;
      VM.Queued_Action_Count := 0;
   end Clear_Actions;

   procedure Run_Script_Op (VM : in out Cnv_VM_State; Ins : Cnv_Instr) is
      V24 : constant U32 := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
   begin
      case Ins.Op is
         --  Op_Add_Title (12) through Op_Spawn (47) are queued for Apply_Cnv_Effects.
         when Op_Add_Title | Op_Remove_Title | Op_Give_Item | Op_Take_Item | Op_Remove_Item |
              Op_Load_Map | Op_Add_Quest | Op_Remove_Quest | Op_Merchant |
              Op_Train | Op_Add_Party | Op_Remove_Party | Op_Show_Msg |
              Op_Bridge_Imprison | Op_Chronicle_Enter | Op_Chronicle_Exit |
              Op_Class_Switch | Op_Adventure | Op_Set_Prop .. Op_Spawn => null;
         when others => return;
      end case;
      if Natural (VM.Queued_Action_Count) >= VM.Queued_Actions'Length then
         VM.Capacity_Exceeded := True;
         return;
      end if;
      case Ins.Op is
         when Op_Add_Title       =>
            VM.Title_Added := V24;
            Set_Owned_Title (VM, V24, True);
         when Op_Remove_Title    =>
            VM.Title_Removed := V24;
            Set_Owned_Title (VM, V24, False);
         when Op_Give_Item       => VM.Gave_Item := U32 (Ins.Arg_Val);
         when Op_Take_Item | Op_Remove_Item => VM.Took_Item := U32 (Ins.Arg_Val);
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
         when Op_Adventure | Op_Set_Prop .. Op_Spawn => null;
         when others             => return;
      end case;
      VM.Queued_Actions (Natural (VM.Queued_Action_Count)) := Ins;
      VM.Queued_Action_Count := VM.Queued_Action_Count + 1;
   end Run_Script_Op;

   type Branch_Stack is array (1 .. 32) of Boolean;

   procedure Run_Script
     (VM : in out Cnv_VM_State; Conditions : Condition_State; Ins : Cnv_Instr;
      Branches : in out Branch_Stack; Depth : in out Natural; Ok : in out Boolean)
   is
      Enabled : constant Boolean := Depth = 0 or else Branches (Depth);
      Parent  : constant Boolean := Depth < 2 or else Branches (Depth - 1);
   begin
      case Ins.Op is
         when Op_If_Title .. Op_If_Not_Item =>
            if Depth = Branches'Last then Ok := False; return; end if;
            Depth := Depth + 1;
            Branches (Depth) := Enabled and then
              (case Ins.Op is
                  when Op_If_Title => Owns_Title (VM, Operand (Ins)),
                  when Op_If_Not_Title => not Owns_Title (VM, Operand (Ins)),
                  when Op_If_Item => Has_Item (VM, Conditions, Ins.Arg_Val),
                  when others => not Has_Item (VM, Conditions, Ins.Arg_Val));
         when Op_Else =>
            if Depth = 0 then Ok := False;
            else Branches (Depth) := Parent and then not Enabled;
            end if;
         when Op_Endif =>
            if Depth = 0 then Ok := False;
            else Depth := Depth - 1;
            end if;
         when others =>
            if Enabled then Run_Script_Op (VM, Ins); end if;
      end case;
   end Run_Script;

   procedure Read_Valid_Node
     (Base     : System.Address;
      Size     : U64;
      Entry_R  : Pak_Cnv_Entry;
      Node_Idx : U32;
      Node     : out Pak_Cnv_Node;
      Ok       : out Boolean)
   is
      Ins : Cnv_Instr;
   begin
      Read_Cnv_Node (Base, Size, Entry_R, Node_Idx, Node, Ok);
      if not Ok then
         return;
      end if;
      if Node.Instr_Start > Entry_R.Bytecode_Count
        or else Node.Instr_Count > Entry_R.Bytecode_Count - Node.Instr_Start
      then
         Ok := False;
      elsif Node.Instr_Count > 0 then
         --  All instructions have the same size and alignment and use modular fields.
         --  A readable last instruction proves the whole contiguous span is readable.
         Read_Cnv_Instr (Base, Size, Entry_R, Node.Instr_Start + (Node.Instr_Count - 1), Ins, Ok);
      end if;
   end Read_Valid_Node;

   procedure Run_Response
     (Base    : System.Address;
      Size    : U64;
      VM      : in out Cnv_VM_State;
      Node    : Pak_Cnv_Node;
      Start_K : U32;
      Conditions : Condition_State;
      Ok : out Boolean)
   is
      Ins : Cnv_Instr;
      Branches : Branch_Stack := (others => False);
      Depth : Natural := 0;
   begin
      Ok := False;
      if Start_K >= Node.Instr_Count then
         return;
      end if;
      Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + Start_K, Ins, Ok);
      if Ok and then Ins.Op = Op_Rsp_Begin then
         for K in Start_K + 1 .. Node.Instr_Count - 1 loop
            Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + K, Ins, Ok);
            exit when not Ok or else Ins.Op = Op_Rsp_Begin or else Ins.Op = Op_Rsp_Next_Node;
            Run_Script (VM, Conditions, Ins, Branches, Depth, Ok);
            if not Ok then return; end if;
         end loop;
      end if;
      Ok := Ok and then Depth = 0 and then not VM.Capacity_Exceeded;
   end Run_Response;

   procedure Enter_Node
     (Base         : System.Address;
      Size         : U64;
      VM           : in out Cnv_VM_State;
      Node_Idx     : U32;
      Chapter_Id   : U16;
      Conditions   : Condition_State;
      Ok           : out Boolean)
   is
      Node         : Pak_Cnv_Node;
      Ins          : Cnv_Instr;
      Inst_Ok      : Boolean;
      In_Rsp       : Boolean := False;
      Cond         : Response_Condition;
      Rsp_Text     : U32 := 0;
      Branches     : Branch_Stack := (others => False);
      Depth        : Natural := 0;
      Slot          : Natural;
      Cur_Rsp_Start : U32 := 0;
   begin
      Ok := False;
      VM.Active := False;
      if VM.Capacity_Exceeded or else Node_Idx >= VM.Entry_Rec.Node_Count then
         return;
      end if;

      Read_Valid_Node (Base, Size, VM.Entry_Rec, Node_Idx, Node, Inst_Ok);
      if not Inst_Ok then
         VM.Active := False;
         return;
      end if;

      VM.Cur_Node_Idx := Node_Idx;
      VM.Say_Str_Id   := Node.Say_Str_Id;
      VM.Choice_Count := 0;
      VM.Choice_Text_Ids   := [others => 0];
      VM.Choice_Next_Nodes := [others => 16#FFFF#];
      VM.Last_Choice_Start := [others => 16#FFFF_FFFF#];

      Inst_Ok := True;
      if Node.Instr_Count > 0 then
         for K in 0 .. Node.Instr_Count - 1 loop
            Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + K, Ins, Inst_Ok);
            exit when not Inst_Ok;

            if Ins.Op = Op_Rsp_Begin then
               if Depth /= 0 then return; end if;
               Cur_Rsp_Start := K;
               In_Rsp    := True;
               Cond     := (others => <>);
               Rsp_Text  := 0;
            elsif In_Rsp then
               case Ins.Op is
                  when Op_Rsp_Text =>
                     Rsp_Text := Operand (Ins);
                  when Op_Rsp_Next_Node =>
                     if Cond.All_Match and then (not Cond.One_Seen or else Cond.One_Match) then
                        if Node_Idx = 0 and then Node.Say_Str_Id = 0 and then Rsp_Text = 0 then
                           if Ins.Arg_Val = 0 or else
                             (Ins.Arg_Val /= Invalid_Idx_U16 and then
                              U32 (Ins.Arg_Val) >= VM.Entry_Rec.Node_Count)
                           then return; end if;
                           Run_Response (Base, Size, VM, Node, Cur_Rsp_Start, Conditions, Inst_Ok);
                           if not Inst_Ok then return; end if;
                           if Ins.Arg_Val = Invalid_Idx_U16 then Ok := True;
                           else
                              Enter_Node (Base, Size, VM, U32 (Ins.Arg_Val), Chapter_Id, Conditions, Ok);
                           end if;
                           return;
                        elsif VM.Choice_Count < Max_Choices and then
                          (Ins.Arg_Val = Invalid_Idx_U16 or else U32 (Ins.Arg_Val) < VM.Entry_Rec.Node_Count)
                        then
                           Slot := Natural (VM.Choice_Count);
                           VM.Choice_Text_Ids (Slot) := Rsp_Text;
                           VM.Choice_Next_Nodes (Slot) := U32 (Ins.Arg_Val);
                           VM.Last_Choice_Start (Slot) := Cur_Rsp_Start;
                           VM.Choice_Count := VM.Choice_Count + 1;
                        end if;
                     end if;
                     In_Rsp := False;
                  when others =>
                     Eval_Cond (VM, Conditions, Chapter_Id, Ins, Cond);
               end case;
            else
               Run_Script (VM, Conditions, Ins, Branches, Depth, Inst_Ok);
               exit when not Inst_Ok or else VM.Capacity_Exceeded;
            end if;
         end loop;
      end if;
      if not Inst_Ok or else In_Rsp or else Depth /= 0 or else VM.Capacity_Exceeded then
         VM.Active := False;
         Ok := False;
         return;
      end if;

      if VM.Choice_Count = 0 and then Node.Rsp_Default_Str_Id /= 0 then
         VM.Choice_Count := 1;
         VM.Choice_Text_Ids (0) := Node.Rsp_Default_Str_Id;
         VM.Choice_Next_Nodes (0) := 16#FFFF#;
      end if;

      VM.Active := VM.Say_Str_Id /= 0 or else VM.Choice_Count > 0;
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
      Ok           : out Boolean;
      Conditions   : Condition_State := (others => <>))
   is
      Ent   : Pak_Cnv_Entry;
      Found : Boolean;
   begin
      VM := (others => <>);
      VM.Owned_Titles := Owned_Titles;
      if Has_Title_Id /= 0 then
         Set_Owned_Title (VM, Has_Title_Id, True);
      end if;
      Ok := False;
      Find_Cnv_By_Name (Base, Size, Header, Cnv_Name, Ent, Found);
      if not Found or else Ent.Node_Count = 0 then
         return;
      end if;
      VM.Entry_Rec := Ent;
      Enter_Node (Base, Size, VM, 0, Chapter_Id, Conditions, Ok);
      if not Ok then
         Clear_Actions (VM);
         VM.Owned_Titles := Owned_Titles;
         VM.Extra_Added := (others => 0);
      end if;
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
      Ok           : out Boolean;
      Conditions   : Condition_State := (others => <>))
   is
      Ent     : Pak_Cnv_Entry;
      Found   : Boolean;
   begin
      VM := (others => <>);
      VM.Owned_Titles := Owned_Titles;
      if Has_Title_Id /= 0 then
         Set_Owned_Title (VM, Has_Title_Id, True);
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
      Enter_Node (Base, Size, VM, 0, Chapter_Id, Conditions, Ok);
      if not Ok then
         Clear_Actions (VM);
         VM.Owned_Titles := Owned_Titles;
         VM.Extra_Added := (others => 0);
      end if;
   end Open_Conversation_By_Id_With_Titles;

   procedure Select_Choice
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      VM           : in out Cnv_VM_State;
      Choice_Idx   : U8;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean;
      Conditions   : Condition_State := (others => <>))
   is
      pragma Unreferenced (Header);
      Next_Node : U32;
      Node      : Pak_Cnv_Node;
      Target    : Pak_Cnv_Node;
      Ins       : Cnv_Instr;
      Inst_Ok   : Boolean;
      Start_K   : U32;
      Work      : Cnv_VM_State := VM;
      Cond      : Response_Condition;
      Found_End : Boolean := False;
   begin
      Ok := False;
      if Has_Title_Id /= 0 then
         Set_Owned_Title (Work, Has_Title_Id, True);
      end if;
      if Work.Capacity_Exceeded or else not VM.Active or else Choice_Idx >= VM.Choice_Count then
         return;
      end if;

      Start_K := VM.Last_Choice_Start (Natural (Choice_Idx));
      Read_Valid_Node (Base, Size, VM.Entry_Rec, VM.Cur_Node_Idx, Node, Inst_Ok);
      if not Inst_Ok then
         return;
      end if;
      Next_Node := VM.Choice_Next_Nodes (Natural (Choice_Idx));
      if Next_Node /= 16#FFFF# then
         if Next_Node >= VM.Entry_Rec.Node_Count then
            return;
         end if;
         Read_Valid_Node (Base, Size, VM.Entry_Rec, Next_Node, Target, Inst_Ok);
         if not Inst_Ok then
            return;
         end if;
      end if;
      if Start_K /= 16#FFFF_FFFF# and then Start_K < Node.Instr_Count then
         Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + Start_K, Ins, Inst_Ok);
         if not Inst_Ok or else Ins.Op /= Op_Rsp_Begin then
            return;
         end if;
         if Start_K + 1 < Node.Instr_Count then
            for K in Start_K + 1 .. Node.Instr_Count - 1 loop
               Read_Cnv_Instr (Base, Size, VM.Entry_Rec, Node.Instr_Start + K, Ins, Inst_Ok);
               exit when not Inst_Ok or else Ins.Op = Op_Rsp_Begin;
               case Ins.Op is
                  when Op_Rsp_Next_Node =>
                     Found_End := U32 (Ins.Arg_Val) = Next_Node;
                     exit;
                  when others => Eval_Cond (Work, Conditions, Chapter_Id, Ins, Cond);
               end case;
            end loop;
         end if;
         if not Found_End or else not Cond.All_Match or else (Cond.One_Seen and then not Cond.One_Match) then
            return;
         end if;
      elsif Start_K /= 16#FFFF_FFFF# or else Next_Node /= 16#FFFF# then
         return;
      end if;

      Clear_Actions (Work);
      if Start_K /= 16#FFFF_FFFF# then
         Run_Response (Base, Size, Work, Node, Start_K, Conditions, Inst_Ok);
         if not Inst_Ok then return; end if;
      end if;
      if Next_Node = 16#FFFF# then
         Work.Active := False;
         Ok := not Work.Capacity_Exceeded;
      else
         Enter_Node (Base, Size, Work, Next_Node, Chapter_Id, Conditions, Ok);
      end if;
      if Ok and then not Work.Capacity_Exceeded then
         VM := Work;
      else
         Ok := False;
      end if;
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
      Ok           : out Boolean;
      Conditions   : Condition_State := (others => <>))
   is
      Work : Cnv_VM_State := VM;
   begin
      Work.Owned_Titles := Owned_Titles;
      Select_Choice (Base, Size, Header, Work, Choice_Idx, Chapter_Id,
                     Has_Title_Id, Ok, Conditions);
      if Ok then
         VM := Work;
      end if;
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

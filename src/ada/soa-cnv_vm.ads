with System;
with SoA.Types; use SoA.Types;
with SoA.ABI;   use SoA.ABI;
with SoA.Items;

package SoA.Cnv_VM is
   pragma Preelaborate;

   Max_Choices : constant := 6;

   type U32_Choices is array (0 .. Max_Choices - 1) of U32;
   type Title_Bitset is array (0 .. 511) of U8;
   type Extra_Title_Array is array (0 .. 15) of U32;
   type Action_Queue is array (0 .. 31) of Cnv_Instr;
   type Cnv_Stats is array (0 .. 18) of I32;
   type Cnv_Inventory is array (0 .. SoA.Items.Max_Backpack_Items - 1) of U16;
   type Cnv_Equipment is array (Equip_Slot) of U16;
   type Condition_State is record
      Backpack : Cnv_Inventory := (others => Invalid_Idx_U16);
      Worn     : Cnv_Equipment := (others => Invalid_Idx_U16);
      Stats    : Cnv_Stats := (others => 0);
      In_Party : Boolean := False;
   end record;

   type Cnv_VM_State is record
      Active             : Boolean := False;
      Entry_Rec          : Pak_Cnv_Entry := (0, 0, 0, 0, 0, 0, 0);
      Cur_Node_Idx       : U32 := 0;
      Say_Str_Id         : U32 := 0;
      Choice_Count       : U8 := 0;
      Choice_Text_Ids    : U32_Choices := [others => 0];
      Choice_Next_Nodes  : U32_Choices := [others => 16#FFFF#];
      Last_Choice_Start  : U32_Choices := [others => 16#FFFF_FFFF#];
      Quest_Added        : U32 := 0;
      Quest_Removed      : U32 := 0;
      Title_Added        : U32 := 0;
      Title_Removed      : U32 := 0;
      Owned_Titles       : Title_Bitset := [others => 0];
      Open_Merchant      : Boolean := False;
      Open_Train         : Boolean := False;
      Show_Msg_Str_Id    : U32 := 0;
      Gave_Item          : U32 := 0;
      Took_Item          : U32 := 0;
      Pending_Map_Str_Id : U32 := 0;
      Class_Switched     : Boolean := False;
      Party_Joined       : Boolean := False;
      Party_Removed      : Boolean := False;
      Bridge_Imprisoned  : Boolean := False;
      Chronicle_Enter    : Boolean := False;
      Chronicle_Exit     : Boolean := False;
      Extra_Added        : Extra_Title_Array := [others => 0];
      Capacity_Exceeded  : Boolean := False;
      --  Script actions for World, in bytecode order with their original operands.
      Queued_Actions     : Action_Queue := [others => (0, 0, 0)];
      Queued_Action_Count : U8 := 0;
   end record;

   procedure Open_Conversation
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Name     : String;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean);

   procedure Open_Conversation_By_Id
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      Cnv_Id       : U32;
      VM           : out Cnv_VM_State;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean);

   procedure Select_Choice
     (Base         : System.Address;
      Size         : U64;
      Header       : Pak_Header;
      VM           : in out Cnv_VM_State;
      Choice_Idx   : U8;
      Chapter_Id   : U16;
      Has_Title_Id : U32;
      Ok           : out Boolean;
      Conditions   : Condition_State := (others => <>));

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
      Conditions   : Condition_State := (others => <>));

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
      Conditions   : Condition_State := (others => <>));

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
      Conditions   : Condition_State := (others => <>));

   procedure Render_Node_Text
     (Base        : System.Address;
      Size        : U64;
      Header      : Pak_Header;
      VM          : Cnv_VM_State;
      Lang        : Lang_Kind;
      Out_Say     : out String;
      Out_Say_Len : out Natural;
      Out_C0      : out String;
      Out_C0_Len  : out Natural);

end SoA.Cnv_VM;

package IBCore
{
   import flash.text.TextField;
   import flash.text.TextFieldAutoSize;
   import flash.text.TextFormat;
   
   // Trimmed copy of ImprovedHUD IBCore/IBHelper.as: SetAndFormatText and getHUDTextField only.
   // getHUDTextField does not call TextFieldEx.setTextAutoSize. ImprovedHUD compiles an empty
   // stub of that class into its SWF, so the call has no effect there either.
   public class IBHelper
   {
      
      public function IBHelper()
      {
         super();
      }
      
      public static function SetAndFormatText(param1:TextField, param2:String, param3:* = null) : Boolean
      {
         if(param1 == null)
         {
            throw new Error("Passed null field to SetAndFormatText");
         }
         if(!param2 || param2 == "")
         {
            param2 = " ";
         }
         // Unchanged text with no colour requested: nothing to do, so skip getTextFormat.
         // A requested colour is always checked against getTextFormat, because textColor
         // does not reflect colours applied with setTextFormat.
         if(param3 == null && param1.text == param2)
         {
            return false;
         }
         var _loc4_:TextFormat = param1.getTextFormat(0,param1.length);
         var previousText:String = param1.text;
         var previousColor:* = _loc4_.color;
         if(param3 != null && param3 is uint)
         {
            _loc4_.color = param3;
         }
         if(previousText == param2 && previousColor === _loc4_.color)
         {
            return false;
         }
         param1.defaultTextFormat = _loc4_;
         param1.text = param2;
         param1.setTextFormat(_loc4_,0,param1.length);
         return previousText != param2 || previousColor !== _loc4_.color;
      }
      
      public static function getHUDTextField(param1:String = "value", param2:Object = null) : TextField
      {
         var _loc3_:TextField = new TextField();
         var _loc4_:TextFormat = new TextFormat("$MAIN_Font_Bold",18,16777162);
         param2 ||= {};
         if(param2.color is uint)
         {
            _loc4_.color = param2.color;
         }
         _loc3_.defaultTextFormat = _loc4_;
         _loc3_.text = "value";
         _loc3_.setTextFormat(_loc4_);
         _loc3_.name = param1;
         _loc3_.autoSize = param2.fieldSize || TextFieldAutoSize.LEFT;
         _loc3_.visible = true;
         _loc3_.x = Number(param2.xOffset) || 0;
         _loc3_.y = Number(param2.yOffset) || 0;
         return _loc3_;
      }
   }
}

package Styles
{
   import IBCore.IBHelper;
   import flash.display.DisplayObjectContainer;
   import flash.text.TextField;
   import flash.text.TextFieldAutoSize;
   import flash.text.TextFormat;
   
   // Text fields of the mod browser window and the number and date formats shown in them. Every field
   // goes through IBAngular.styleTextField ($MAIN_Font_Bold, no embedded font, black glow).
   public final class ModText
   {
      
      public function ModText()
      {
         super();
         throw new Error("ModText is a static field library.");
      }
      
      public static function createField(layer:DisplayObjectContainer, fieldName:String, value:String, color:uint, align:String = "left", multiline:Boolean = false) : TextField
      {
         var field:TextField = IBHelper.getHUDTextField(fieldName,{"color":color});
         field.autoSize = TextFieldAutoSize.NONE;
         field.multiline = multiline;
         field.wordWrap = multiline;
         var format:TextFormat = field.defaultTextFormat;
         format.align = align;
         field.defaultTextFormat = format;
         field.setTextFormat(format);
         IBHelper.SetAndFormatText(field,value,color);
         IBAngular.styleTextField(field,0,color);
         layer.addChild(field);
         return field;
      }
      
      public static function setText(field:TextField, value:String, color:uint) : void
      {
         IBHelper.SetAndFormatText(field,value,color);
         IBAngular.styleTextField(field,0,color);
      }
      
      // Cuts the text and appends "..." until it fits the field width.
      public static function setFittedText(field:TextField, value:String, color:uint) : void
      {
         setText(field,value,color);
         var limit:Number = field.width - 5;
         var keep:int = value.length;
         while(field.textWidth > limit && keep > 1)
         {
            keep = Math.min(keep - 1,Math.max(1,int(keep * limit / field.textWidth) - 1));
            setText(field,value.substr(0,keep) + "...",color);
         }
      }
      
      public static function setSize(field:TextField, size:Number, color:uint, letterSpacing:Number = 0) : void
      {
         IBAngular.styleTextField(field,size,color);
         var format:TextFormat = field.defaultTextFormat;
         if(Number(format.letterSpacing) == letterSpacing)
         {
            return;
         }
         format.letterSpacing = letterSpacing;
         field.defaultTextFormat = format;
         if(field.length > 0)
         {
            field.setTextFormat(format,0,field.length);
         }
      }
      
      public static function place(field:TextField, x:Number, y:Number, width:Number, height:Number) : void
      {
         field.x = x;
         field.y = y;
         field.width = Math.max(0,width);
         field.height = height;
      }
      
      public static function lineHeight(size:Number) : Number
      {
         return Math.ceil(size * 1.3) + 4;
      }
      
      // 1234567 -> "1,234,567"
      public static function formatCount(value:Number) : String
      {
         var digits:String = String(Math.floor(Math.abs(value)));
         var grouped:String = "";
         while(digits.length > 3)
         {
            grouped = "," + digits.substr(digits.length - 3) + grouped;
            digits = digits.substr(0,digits.length - 3);
         }
         return (value < 0 ? "-" : "") + digits + grouped;
      }
      
      // 651246 -> "651K", 9949 -> "9.9K", 1203456 -> "1.2M". Values below 1000 are written in full.
      public static function formatCompact(value:Number) : String
      {
         if(value < 1000)
         {
            return String(Math.floor(value));
         }
         if(value < 1000000)
         {
            return value < 10000 ? String(Math.floor(value / 100) / 10) + "K" : Math.floor(value / 1000) + "K";
         }
         return value < 10000000 ? String(Math.floor(value / 100000) / 10) + "M" : Math.floor(value / 1000000) + "M";
      }
      
      // File size in KB, as the page JSON gives it: 46 -> "46 KB", 512 -> "512 KB", 1417 -> "1.4 MB".
      public static function formatFileSize(kilobytes:Number) : String
      {
         if(kilobytes < 1024)
         {
            return Math.round(kilobytes) + " KB";
         }
         return (kilobytes / 1024).toFixed(1) + " MB";
      }
      
      // "2026-03-17T20:04:30Z" -> "2026-03-17"
      public static function formatDate(timestamp:String) : String
      {
         return timestamp.length >= 10 ? timestamp.substr(0,10) : timestamp;
      }
   }
}

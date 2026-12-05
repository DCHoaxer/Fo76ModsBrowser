package Styles
{
   import flash.filters.GlowFilter;
   import flash.text.TextField;
   import flash.text.TextFormat;
   import flash.utils.Dictionary;
   
   // Trimmed copy of ImprovedHUD Styles/IBAngular.as: colour constants and styleTextField only.
   public final class IBAngular
   {
      
      public static const PANEL_COLOR:uint = 526861;
      
      public static const PANEL_ALPHA:Number = 0;
      
      public static const RULE_COLOR:uint = 14140299;
      
      public static const ACCENT_COLOR:uint = 16777162;
      
      public static const PRIMARY_TEXT_COLOR:uint = 16777162;
      
      public static const SECONDARY_TEXT_COLOR:uint = 14470043;
      
      private static const TEXT_GLOW_APPLIED:Dictionary = new Dictionary(true);
      
      public function IBAngular()
      {
         super();
         throw new Error("IBAngular is a static HUD style library.");
      }
      
      public static function styleTextField(field:TextField, size:Number = 0, color:* = null) : void
      {
         if(field == null)
         {
            return;
         }
         var defaultFormat:TextFormat = field.defaultTextFormat;
         var format:TextFormat = field.length > 0 ? field.getTextFormat(0,field.length) : defaultFormat;
         if(format == null)
         {
            format = new TextFormat();
         }
         var hasColor:Boolean = color is uint || color is int || color is Number;
         var formatMatches:Boolean = format.font == "$MAIN_Font_Bold" && format.bold === true && (size <= 0 || format.size == size) && (!hasColor || format.color == uint(color));
         if(formatMatches && field.length > 0)
         {
            formatMatches = defaultFormat.font == "$MAIN_Font_Bold" && defaultFormat.bold === true && (size <= 0 || defaultFormat.size == size) && (!hasColor || defaultFormat.color == uint(color));
         }
         if(!formatMatches)
         {
            format.font = "$MAIN_Font_Bold";
            format.bold = true;
            if(size > 0)
            {
               format.size = size;
            }
            if(hasColor)
            {
               format.color = uint(color);
            }
            field.defaultTextFormat = format;
            if(field.length > 0)
            {
               field.setTextFormat(format,0,field.length);
            }
         }
         if(field.embedFonts)
         {
            field.embedFonts = false;
         }
         if(field.selectable)
         {
            field.selectable = false;
         }
         if(field.mouseEnabled)
         {
            field.mouseEnabled = false;
         }
         if(TEXT_GLOW_APPLIED[field] !== true)
         {
            field.filters = [new GlowFilter(0,1,2,2,4,1)];
            TEXT_GLOW_APPLIED[field] = true;
         }
      }
   }
}

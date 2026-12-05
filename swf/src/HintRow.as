package
{
   import Styles.ModText;
   import Styles.WitcherOrnament;
   import Styles.WitcherTheme;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.geom.Rectangle;
   import flash.text.TextField;
   import flash.text.TextFieldAutoSize;
   import flash.text.TextFormat;

   // A row of hint plates like the buttons at the bottom of the Witcher 3 mod page: a dark plate with a
   // 1 px border, the key in brackets in tan and the action in orange-tan. The footer of the list page
   // and the bottom of the mod page each have one. The field pools only grow.
   public class HintRow extends Sprite
   {

      // The game draws pad buttons as letters of its controller font (GlobalFunc.ButtonMappingToFontKey in
      // seventysixmenu.swf: Xenon_A "A", Xenon_X "C", Xenon_L1 "G", ...). The face is the one BrowserHistory
      // uses for its footer hint; the font has to be set with setTextFormat on an embedFonts field.
      private static const PAD_FONT:String = "$Controller_Buttons_inverted";

      private static const PAD_GLYPHS:Object = {
         "A":"A",
         "B":"B",
         "X":"C",
         "Y":"D",
         "View":"E",
         "LS":"F",
         "LB":"G",
         "LT":"I",
         "RS":"K",
         "RB":"L",
         "RT":"N",
         "Start":"O",
         "Left":"T",
         "Right":"U",
         "Down":"V",
         "Up":"W"
      };

      // True while a pad is connected: a key text made of pad button names ("A", "LB/RB") is drawn as
      // controller glyphs instead of "[A]". Other key texts stay text.
      public var padGlyphs:Boolean = false;

      private var glyphFields:Array = [];

      private var plates:Shape = new Shape();

      private var keyFields:Array = [];

      private var labelFields:Array = [];

      // Rectangle and action id of each shown plate, in the coordinates of this row.
      private var plateRects:Array = [];

      private var plateIds:Array = [];

      public function HintRow()
      {
         super();
         this.mouseEnabled = false;
         this.mouseChildren = false;
         this.addChild(this.plates);
      }

      // entries: arrays of [key text, label] or [key text, label, action id]. An entry with an empty key
      // text is skipped. size is the text size in pixels. The plates start at x = 0 and are centered on
      // y = 0. Returns the width of the row. idAt finds the action id of a plate again.
      public function setHints(entries:Array, size:Number) : Number
      {
         this.plateRects = [];
         this.plateIds = [];
         var shown:Array = [];
         for each(var entry:Array in entries)
         {
            if(String(entry[0]) != "")
            {
               shown.push(entry);
            }
         }
         while(this.keyFields.length < shown.length)
         {
            var index:int = this.keyFields.length;
            this.keyFields.push(ModText.createField(this,"hint_key_" + index," ",WitcherTheme.HINT_KEY));
            this.labelFields.push(ModText.createField(this,"hint_label_" + index," ",WitcherTheme.HINT_LABEL));
            this.glyphFields.push(HintRow.createGlyphField(this));
         }
         var plateHeight:Number = Math.round(size * 1.8);
         var padding:Number = Math.round(size * 0.6);
         var innerGap:Number = Math.round(size * 0.4);
         var plateGap:Number = Math.round(size * 0.7);
         var lineH:Number = ModText.lineHeight(size);
         var g:* = this.plates.graphics;
         g.clear();
         var x:Number = 0;
         for(var i:int = 0; i < this.keyFields.length; i++)
         {
            var keyField:TextField = this.keyFields[i] as TextField;
            var labelField:TextField = this.labelFields[i] as TextField;
            var glyphField:TextField = this.glyphFields[i] as TextField;
            var glyphs:String = i < shown.length && this.padGlyphs ? HintRow.glyphsFor(String((shown[i] as Array)[0])) : "";
            keyField.visible = i < shown.length && glyphs == "";
            glyphField.visible = glyphs != "";
            labelField.visible = i < shown.length;
            if(i >= shown.length)
            {
               continue;
            }
            var keyWidth:Number;
            if(glyphs != "")
            {
               var glyphSize:Number = Math.round(size * 1.15);
               var glyphFormat:TextFormat = new TextFormat(PAD_FONT,glyphSize,WitcherTheme.HINT_KEY);
               glyphField.defaultTextFormat = glyphFormat;
               glyphField.text = glyphs;
               glyphField.setTextFormat(glyphFormat);
               keyWidth = Math.ceil(glyphField.textWidth);
               glyphField.x = x + padding - 2;
               glyphField.y = -Math.round(glyphField.height / 2);
            }
            else
            {
               ModText.setSize(keyField,size,WitcherTheme.HINT_KEY);
               ModText.setText(keyField,"[" + String((shown[i] as Array)[0]) + "]",WitcherTheme.HINT_KEY);
               keyWidth = Math.ceil(keyField.textWidth);
            }
            ModText.setSize(labelField,size,WitcherTheme.HINT_LABEL);
            ModText.setText(labelField,String((shown[i] as Array)[1]),WitcherTheme.HINT_LABEL);
            var labelWidth:Number = Math.ceil(labelField.textWidth);
            var plateWidth:Number = padding * 2 + keyWidth + innerGap + labelWidth;
            g.beginFill(WitcherTheme.HINT_PLATE,1);
            g.drawRect(x,-plateHeight / 2,plateWidth,plateHeight);
            g.endFill();
            WitcherOrnament.outline(g,x,-plateHeight / 2,plateWidth,plateHeight,WitcherTheme.HINT_BORDER,1);
            ModText.place(keyField,x + padding - 2,-lineH / 2,keyWidth + 6,lineH);
            ModText.place(labelField,x + padding + keyWidth + innerGap - 2,-lineH / 2,labelWidth + 6,lineH);
            this.plateRects.push(new Rectangle(x,-plateHeight / 2,plateWidth,plateHeight));
            this.plateIds.push((shown[i] as Array).length > 2 ? String((shown[i] as Array)[2]) : "");
            x += plateWidth + plateGap;
         }
         return Math.max(0,x - plateGap);
      }

      // The glyph letters for a key text of pad button names separated by "/" ("LB/RB" -> "GL"); "" when a
      // part is not a pad button name.
      private static function glyphsFor(keyText:String) : String
      {
         var letters:String = "";
         for each(var part:String in keyText.split("/"))
         {
            if(!PAD_GLYPHS.hasOwnProperty(part))
            {
               return "";
            }
            letters += String(PAD_GLYPHS[part]);
         }
         return letters;
      }

      private static function createGlyphField(layer:Sprite) : TextField
      {
         var field:TextField = new TextField();
         field.embedFonts = true;
         field.selectable = false;
         field.mouseEnabled = false;
         field.multiline = false;
         field.wordWrap = false;
         field.autoSize = TextFieldAutoSize.LEFT;
         field.visible = false;
         layer.addChild(field);
         return field;
      }

      // The action id of the plate under a point given in the coordinates of this row; "" when there
      // is none or the plate has no id.
      public function idAt(localX:Number, localY:Number) : String
      {
         for(var i:int = 0; i < this.plateRects.length; i++)
         {
            if((this.plateRects[i] as Rectangle).contains(localX,localY))
            {
               return String(this.plateIds[i]);
            }
         }
         return "";
      }
   }
}

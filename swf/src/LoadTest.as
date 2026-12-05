package
{
   import IBCore.IBHelper;
   import Styles.IBAngular;
   import flash.display.MovieClip;
   import flash.text.TextField;
   import flash.text.TextFieldAutoSize;
   
   // Test SWF. The plugin loads it with flash.display.Loader to check that the main menu
   // accepts a loaded SWF, that invoke("ping") reaches the document object, and which of two ways
   // of drawing game-font text renders in seventysixmenu.swf:
   //  A: the IBAngular way, $MAIN_Font_Bold with embedFonts = false.
   //  B: embedFonts = true with htmlText <font face='$MAIN_Font'>.
   // The two captions use the default device font so they show even when both fields stay blank.
   [SWF(width="400", height="300", backgroundColor="#202020", frameRate="30")]
   public dynamic class LoadTest extends MovieClip
   {
      
      public function LoadTest()
      {
         super();
         this.graphics.beginFill(0xFF0000,1);
         this.graphics.drawRect(0,0,200,100);
         this.graphics.endFill();
         this.addChild(this.createCaption("A: embedFonts=false, $MAIN_Font_Bold (IBAngular)",8,108));
         var fieldA:TextField = IBHelper.getHUDTextField("labelA");
         fieldA.x = 12;
         fieldA.y = 126;
         IBHelper.SetAndFormatText(fieldA,"xScal LoadTest",IBAngular.PRIMARY_TEXT_COLOR);
         IBAngular.styleTextField(fieldA,18,IBAngular.PRIMARY_TEXT_COLOR);
         this.addChild(fieldA);
         this.addChild(this.createCaption("B: embedFonts=true, htmlText font face $MAIN_Font",8,168));
         var fieldB:TextField = new TextField();
         fieldB.name = "labelB";
         fieldB.embedFonts = true;
         fieldB.autoSize = TextFieldAutoSize.LEFT;
         fieldB.selectable = false;
         fieldB.x = 12;
         fieldB.y = 186;
         fieldB.htmlText = "<font face='$MAIN_Font' size='18' color='#FFFFCA'>xScal LoadTest</font>";
         this.addChild(fieldB);
      }
      
      public function ping() : String
      {
         return "LoadTest ok";
      }
      
      private function createCaption(text:String, x:Number, y:Number) : TextField
      {
         var caption:TextField = new TextField();
         caption.autoSize = TextFieldAutoSize.LEFT;
         caption.selectable = false;
         caption.textColor = 0xFFFFFF;
         caption.text = text;
         caption.x = x;
         caption.y = y;
         return caption;
      }
   }
}

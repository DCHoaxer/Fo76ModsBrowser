package
{
   import flash.display.DisplayObject;
   import flash.display.Loader;
   import flash.utils.ByteArray;

   // A picture that Loader.loadBytes decoded from an "encoded" image. The game's Scaleform build cannot
   // use runtime BitmapData (setPixels, setPixel32 and clone() throw Error #2015), so the picture stays a
   // display object of the loaded file and is never copied into a BitmapData.
   // A display object can have only one parent. The first ImageView that shows the image takes the
   // loaded content; every further view loads its own copy from bytes. A view that stops showing the
   // image gives the content back, so a later view can take it again without another load.
   public class LoadedImage
   {

      // The decoded file, kept for the views that cannot take the content.
      public var bytes:ByteArray = null;

      // Size of the picture in pixels (the size of the content when it was loaded).
      public var width:Number = 0;

      public var height:Number = 0;

      // Set to false by dispose(); views then drop their content instead of giving it back.
      public var alive:Boolean = true;

      private var loader:Loader = null;

      private var content:DisplayObject = null;

      public function LoadedImage(bytes:ByteArray, loader:Loader, content:DisplayObject, width:Number, height:Number)
      {
         super();
         this.bytes = bytes;
         this.loader = loader;
         this.content = content;
         this.width = width;
         this.height = height;
      }

      // The loaded content, or null when a view already holds it. The caller must add it to its own
      // display list.
      public function takeContent() : DisplayObject
      {
         var taken:DisplayObject = this.content;
         this.content = null;
         return taken;
      }

      // Called by the view that took the content, after it removed the content from its display list.
      public function returnContent(returned:DisplayObject) : void
      {
         if(this.alive)
         {
            this.content = returned;
         }
      }

      // Removes the content from its parent and unloads the Loader. A view that still holds the content
      // sees alive == false when it lets go of it.
      public function dispose() : void
      {
         this.alive = false;
         if(this.content != null && this.content.parent != null)
         {
            this.content.parent.removeChild(this.content);
         }
         this.content = null;
         this.bytes = null;
         if(this.loader != null)
         {
            try
            {
               this.loader.unload();
            }
            catch(notLoaded:Error)
            {
               // unload() has nothing to remove when the load did not finish.
            }
            this.loader = null;
         }
      }
   }
}

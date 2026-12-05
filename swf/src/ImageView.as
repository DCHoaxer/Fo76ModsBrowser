package
{
   import Styles.WitcherOrnament;
   import flash.display.BitmapData;
   import flash.display.DisplayObject;
   import flash.display.Loader;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.events.Event;
   import flash.events.IOErrorEvent;

   // Shows one stored image (ThumbnailStore.getImage) scaled to cover a rectangle, centered, with the
   // overhang cut off. The rectangle starts at (0,0) of the view.
   //  LoadedImage        a display object, scaled and clipped with a mask Shape. The first view takes the
   //                     stored content; another view of the same image loads its own copy from the
   //                     stored bytes (asynchronous, the placeholder shows until it is ready).
   //  ThumbnailMosaic,   drawn with Graphics (WitcherOrnament.coverFill), as before.
   //  BitmapData
   //  null               placeholder art.
   // setImage with the object that is already shown does nothing, so a refresh of a card does not
   // reload the picture.
   public class ImageView extends Sprite
   {

      // Loads started by views that could not take the content of a LoadedImage, and how many of
      // them failed. Counted for all views, shown by ModBrowser.diagnostics().
      public static var reloadCount:int = 0;

      public static var reloadFailedCount:int = 0;

      private var backdrop:Shape = new Shape();

      private var art:Shape = new Shape();

      private var holder:Sprite = new Sprite();

      private var clip:Shape = new Shape();

      private var backgroundColor:uint = 0;

      private var areaWidth:Number = 0;

      private var areaHeight:Number = 0;

      private var image:Object = null;

      // What the holder shows for a LoadedImage: the stored content, or the Loader of this view.
      private var shown:DisplayObject = null;

      // True when shown is the content taken from the LoadedImage, which must be given back.
      private var shownIsStoredContent:Boolean = false;

      // The Loader of this view while its copy of a LoadedImage loads or is shown.
      private var ownLoader:Loader = null;

      // True when the extra load for the current image failed; it is not tried again for this image.
      private var loadFailed:Boolean = false;

      public function ImageView(backgroundColor:uint)
      {
         super();
         this.backgroundColor = backgroundColor;
         this.mouseEnabled = false;
         this.mouseChildren = false;
         this.addChild(this.backdrop);
         this.addChild(this.art);
         this.addChild(this.holder);
         this.addChild(this.clip);
      }

      public function get currentImage() : Object
      {
         return this.image;
      }

      // image is a LoadedImage, ThumbnailMosaic, BitmapData or null.
      public function setImage(newImage:Object) : void
      {
         if(newImage === this.image)
         {
            return;
         }
         this.releaseImage();
         this.image = newImage;
         this.loadFailed = false;
         this.showImage();
      }

      public function setArea(width:Number, height:Number) : void
      {
         if(width == this.areaWidth && height == this.areaHeight)
         {
            return;
         }
         this.areaWidth = width;
         this.areaHeight = height;
         this.showImage();
      }

      // Removes the image and shows the placeholder.
      public function clearImage() : void
      {
         this.setImage(null);
      }

      // Stops a running load and lets go of the display objects.
      private function releaseImage() : void
      {
         if(this.ownLoader != null)
         {
            this.ownLoader.contentLoaderInfo.removeEventListener(Event.COMPLETE,this.onOwnLoadComplete);
            this.ownLoader.contentLoaderInfo.removeEventListener(IOErrorEvent.IO_ERROR,this.onOwnLoadError);
            try
            {
               this.ownLoader.close();
            }
            catch(notLoading:Error)
            {
               // close() throws when the load already finished.
            }
            try
            {
               this.ownLoader.unload();
            }
            catch(notLoaded:Error)
            {
               // unload() has nothing to remove after a failed or cancelled load.
            }
            this.ownLoader = null;
         }
         if(this.shown != null)
         {
            this.shown.mask = null;
            if(this.shown.parent == this.holder)
            {
               this.holder.removeChild(this.shown);
            }
            if(this.shownIsStoredContent && this.image is LoadedImage)
            {
               LoadedImage(this.image).returnContent(this.shown);
            }
            this.shown = null;
            this.shownIsStoredContent = false;
         }
      }

      // Draws the current image in the current area. A LoadedImage that is not shown yet is taken or
      // loaded here.
      private function showImage() : void
      {
         this.backdrop.graphics.clear();
         this.art.graphics.clear();
         this.clip.graphics.clear();
         if(this.areaWidth <= 0 || this.areaHeight <= 0)
         {
            return;
         }
         this.backdrop.graphics.beginFill(this.backgroundColor,1);
         this.backdrop.graphics.drawRect(0,0,this.areaWidth,this.areaHeight);
         this.backdrop.graphics.endFill();
         if(this.image is LoadedImage)
         {
            this.showLoadedImage(LoadedImage(this.image));
            return;
         }
         if(this.image != null)
         {
            WitcherOrnament.coverFill(this.art.graphics,this.image,0,0,this.areaWidth,this.areaHeight);
            return;
         }
         WitcherOrnament.placeholderArt(this.art.graphics,0,0,this.areaWidth,this.areaHeight);
      }

      private function showLoadedImage(loaded:LoadedImage) : void
      {
         if(this.shown == null && this.ownLoader == null && !this.loadFailed)
         {
            var content:DisplayObject = loaded.takeContent();
            if(content != null)
            {
               this.shown = content;
               this.shownIsStoredContent = true;
               this.holder.addChild(content);
            }
            else if(loaded.bytes != null)
            {
               this.startOwnLoad(loaded);
            }
         }
         if(this.shown == null)
         {
            WitcherOrnament.placeholderArt(this.art.graphics,0,0,this.areaWidth,this.areaHeight);
            return;
         }
         this.placeShown(loaded);
      }

      // Scales shown to cover the area, centers it and clips it with the mask.
      private function placeShown(loaded:LoadedImage) : void
      {
         var scale:Number = Math.max(this.areaWidth / loaded.width,this.areaHeight / loaded.height);
         this.shown.scaleX = scale;
         this.shown.scaleY = scale;
         this.shown.x = (this.areaWidth - loaded.width * scale) / 2;
         this.shown.y = (this.areaHeight - loaded.height * scale) / 2;
         this.clip.graphics.beginFill(0,1);
         this.clip.graphics.drawRect(0,0,this.areaWidth,this.areaHeight);
         this.clip.graphics.endFill();
         this.shown.mask = this.clip;
      }

      private function startOwnLoad(loaded:LoadedImage) : void
      {
         reloadCount++;
         this.ownLoader = new Loader();
         this.ownLoader.contentLoaderInfo.addEventListener(Event.COMPLETE,this.onOwnLoadComplete);
         this.ownLoader.contentLoaderInfo.addEventListener(IOErrorEvent.IO_ERROR,this.onOwnLoadError);
         try
         {
            this.ownLoader.loadBytes(loaded.bytes);
         }
         catch(failure:Error)
         {
            reloadFailedCount++;
            trace("ImageView: loadBytes failed",failure);
            this.dropOwnLoader();
         }
      }

      private function onOwnLoadComplete(event:Event) : void
      {
         if(this.ownLoader == null || event.target != this.ownLoader.contentLoaderInfo)
         {
            return;
         }
         var content:DisplayObject = null;
         try
         {
            content = this.ownLoader.content;
         }
         catch(failure:Error)
         {
            trace("ImageView: no content after loadBytes",failure);
         }
         if(content == null || !(this.image is LoadedImage))
         {
            reloadFailedCount++;
            this.dropOwnLoader();
            return;
         }
         this.ownLoader.contentLoaderInfo.removeEventListener(Event.COMPLETE,this.onOwnLoadComplete);
         this.ownLoader.contentLoaderInfo.removeEventListener(IOErrorEvent.IO_ERROR,this.onOwnLoadError);
         this.shown = this.ownLoader;
         this.shownIsStoredContent = false;
         this.holder.addChild(this.ownLoader);
         this.art.graphics.clear();
         this.placeShown(LoadedImage(this.image));
      }

      private function onOwnLoadError(event:Event) : void
      {
         if(this.ownLoader == null || event.target != this.ownLoader.contentLoaderInfo)
         {
            return;
         }
         reloadFailedCount++;
         trace("ImageView: loadBytes error",event);
         this.dropOwnLoader();
      }

      // The extra load failed: the placeholder stays.
      private function dropOwnLoader() : void
      {
         this.loadFailed = true;
         this.ownLoader.contentLoaderInfo.removeEventListener(Event.COMPLETE,this.onOwnLoadComplete);
         this.ownLoader.contentLoaderInfo.removeEventListener(IOErrorEvent.IO_ERROR,this.onOwnLoadError);
         this.ownLoader = null;
      }
   }
}

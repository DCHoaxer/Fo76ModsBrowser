package
{
      import flash.display.BitmapData;
   import flash.display.DisplayObject;
   import flash.display.Loader;
   import flash.events.Event;
   import flash.events.IOErrorEvent;
   import flash.events.TimerEvent;
   import flash.geom.Rectangle;
   import flash.utils.ByteArray;
   import flash.utils.Dictionary;
   import flash.utils.Endian;
   import flash.utils.Timer;

   // Thumbnails by modId for the current and the previous page. The plugin sends them with
   // ModBrowser.setThumbnail in one of two formats:
   //  "encoded": base64 of an image file, in practice a small SWF with one bitmap shape (the game's
   //            Scaleform build cannot load PNG bytes). The SWF decodes the base64 and hands the bytes
   //            to Loader.loadBytes. The loaded content (a MovieClip or a Bitmap) is stored as a
   //            LoadedImage with the bytes; it is never copied into a BitmapData, because runtime
   //            BitmapData is unusable in that build. When the load fails, errors, has no content of
   //            a positive size or takes longer than LOAD_TIMEOUT_MS, onFailed(modId, reason) is called
   //            once for that modId so the plugin can send "bgra" instead.
   //  "bgra":   "W,H," followed by base64 of W*H*4 bytes, one big-endian uint32 per pixel in ARGB order.
   //            Which BitmapData calls the game supports is not known either, so the pixels are written
   //            with the first of these methods that works. A failed method is never tried again in the
   //            same session:
   //              setPixels    one call, checked afterwards by reading nine pixels back with getPixel
   //              setPixel32   (or setPixel) per pixel, ROWS_PER_FRAME rows per frame, MAX_ACTIVE_JOBS
   //                           thumbnails at a time; update() must be called once per frame
   //              mosaic       when no BitmapData can be created or written: a ThumbnailMosaic of averaged
   //                           cells that is drawn with beginFill/drawRect
   // Images are LoadedImage ("encoded"), BitmapData, or ThumbnailMosaic for the last method. ImageView
   // shows them. The BitmapData and LoadedImage of a modId that is on neither of the last two pages is
   // disposed when a page arrives.
   // The pictures of the mod page (setDetailImage) go through the same two formats and the same
   // methods. They are stored under a negative key made from modId and image index, which no
   // thumbnail can have, so setPageIds leaves them alone; disposeDetailImages removes them. Their
   // failures are reported to onFailed with the real modId and "detail:" in front of the reason.
   // describe() lists the working method and the first failure texts of each method for the plugin log.
   public class ThumbnailStore
   {

      public static const LOAD_TIMEOUT_MS:int = 3000;

      private static const MAX_SIDE:int = 2048;

      private static const ROWS_PER_FRAME:int = 40;

      private static const MOSAIC_COLUMNS:int = 64;

      private static const MOSAIC_ROWS_PER_FRAME:int = 4;

      private static const MAX_ACTIVE_JOBS:int = 2;

      private static const MAX_FAILURE_TEXTS:int = 3;

      private static const MAX_FAILURE_LENGTH:int = 150;

      // Largest number of pictures stored for one mod page. Index 0 is the large picture.
      public static const MAX_DETAIL_IMAGES:int = 16;

      // Called with (modId:int) when a thumbnail was stored.
      public var onChanged:Function = null;

      // Called with (modId:int, index:int) when a picture of the mod page was stored.
      public var onDetailChanged:Function = null;

      // Called with (modId:int, reason:String), at most once per modId and format while it stays on the
      // last two pages. reason starts with "encoded:" or "bgra:", then the failed stage and the error.
      public var onFailed:Function = null;

      public var encodedOkCount:int = 0;

      public var encodedFailedCount:int = 0;

      public var bgraOkCount:int = 0;

      public var bgraFailedCount:int = 0;

      // Pictures of the mod page that were stored, and failures reported for them (also in the counters above).
      public var detailOkCount:int = 0;

      public var detailFailedCount:int = 0;

      // "encoded" loads that completed without usable content (counted in encodedFailedCount as well).
      public var encodedContentFailedCount:int = 0;

      // The method of the thumbnail that was stored last: "encoded", "setPixels", "setPixel32",
      // "setPixel", "mosaic", or "none".
      private var lastMethod:String = "none";

      // Session-wide results. A method that failed once is not used again.
      private var bitmapBroken:Boolean = false;

      private var setPixelsBroken:Boolean = false;

      private var setPixel32Broken:Boolean = false;

      private var setPixelBroken:Boolean = false;

      // True when getPixel threw, so written pixels cannot be read back.
      private var verifyUnavailable:Boolean = false;

      // "group:stage" -> Array of the first failure texts; failureStages keeps the order of the keys.
      private var failureTexts:Object = {};

      private var failureStages:Array = [];

      // String(modId) -> LoadedImage, BitmapData or ThumbnailMosaic
      private var images:Object = {};

      // String(modId) -> PendingLoad
      private var pending:Object = {};

      // Thumbnails that are written pixel by pixel (FillJob), oldest first. The first MAX_ACTIVE_JOBS
      // get rows in each update().
      private var jobs:Array = [];

      // String(modId) -> true once onFailed was called for it, one object per format
      private var encodedFailureReported:Object = {};

      private var bgraFailureReported:Object = {};

      private var currentPageIds:Object = {};

      private var previousPageIds:Object = {};

      // LoaderInfo and Timer objects -> PendingLoad
      private var pendingByEventTarget:Dictionary = new Dictionary();

      public function ThumbnailStore()
      {
         super();
      }

      // First line: counters and methods. One more line per stored failure text.
      public function describe() : String
      {
         var broken:Array = [];
         if(this.bitmapBroken)
         {
            broken.push("newBitmap");
         }
         if(this.setPixelsBroken)
         {
            broken.push("setPixels");
         }
         if(this.setPixel32Broken)
         {
            broken.push("setPixel32");
         }
         if(this.setPixelBroken)
         {
            broken.push("setPixel");
         }
         if(this.verifyUnavailable)
         {
            broken.push("getPixel");
         }
         var text:String = "thumbs=encodedOk:" + this.encodedOkCount + " encodedFailed:" + this.encodedFailedCount + " bgraOk:" + this.bgraOkCount + " bgraFailed:" + this.bgraFailedCount + " thumbMethod=" + this.lastMethod + " thumbBroken=" + (broken.length > 0 ? broken.join(",") : "none") + " fillJobs=" + this.jobs.length + " imageViewReloads:" + ImageView.reloadCount + " imageViewReloadFailed:" + ImageView.reloadFailedCount + " encoded:contentFailed:" + this.encodedContentFailedCount;
         for each(var stageKey:String in this.failureStages)
         {
            for each(var failureText:String in this.failureTexts[stageKey])
            {
               text += "\nthumbFailure " + failureText;
            }
         }
         return text;
      }

      // Null when no thumbnail is stored for the modId. Otherwise a LoadedImage, a BitmapData or a ThumbnailMosaic.
      public function getImage(modId:int) : Object
      {
         return this.images[String(modId)];
      }

      public function getDetailImage(modId:int, index:int) : Object
      {
         return this.images[String(detailKey(modId,index))];
      }

      // index 0 is the large picture, 1 and up are the further gallery pictures. Same formats as setThumbnail.
      public function setDetailImage(modId:int, index:int, format:String, data:String) : void
      {
         if(index < 0 || index >= MAX_DETAIL_IMAGES)
         {
            trace("setDetailImage: index",index,"is out of range for mod",modId);
            return;
         }
         this.setThumbnail(detailKey(modId,index),format,data);
      }

      // Disposes every picture of the mod page, and cancels loads and fills still running for them.
      public function disposeDetailImages(modId:int) : void
      {
         for(var index:int = 0; index < MAX_DETAIL_IMAGES; index++)
         {
            var key:int = detailKey(modId,index);
            var keyText:String = String(key);
            this.cancelPending(key);
            this.cancelJob(key);
            if(this.images[keyText] != null)
            {
               this.disposeImage(this.images[keyText]);
               delete this.images[keyText];
            }
            delete this.encodedFailureReported[keyText];
            delete this.bgraFailureReported[keyText];
         }
      }

      // Key of a mod page picture. Negative, so it never equals the modId of a thumbnail.
      private static function detailKey(modId:int, index:int) : int
      {
         return -(modId * MAX_DETAIL_IMAGES + index + 1);
      }

      private static function detailModId(key:int) : int
      {
         return int((-key - 1) / MAX_DETAIL_IMAGES);
      }

      private static function detailIndex(key:int) : int
      {
         return (-key - 1) % MAX_DETAIL_IMAGES;
      }

      public function setThumbnail(modId:int, format:String, data:String) : void
      {
         if(format == "encoded")
         {
            this.loadEncoded(modId,data);
         }
         else if(format == "bgra")
         {
            this.loadBgra(modId,data);
         }
         else
         {
            trace("setThumbnail: unknown format",format,"for mod",modId);
         }
      }

      // Called once per frame. Writes rows of the thumbnails that are filled pixel by pixel.
      public function update() : void
      {
         var index:int = 0;
         while(index < this.jobs.length && index < MAX_ACTIVE_JOBS)
         {
            var job:FillJob = this.jobs[index] as FillJob;
            var finished:Boolean = false;
            try
            {
               finished = this.runJob(job);
            }
            catch(jobFailure:Error)
            {
               this.failBgra(job.modId,this.recordFailure("bgra","job",jobFailure));
               this.disposeJob(job);
               finished = true;
            }
            if(finished)
            {
               this.jobs.splice(index,1);
            }
            else
            {
               index++;
            }
         }
      }

      // Called when a page arrives. Thumbnails of mods that are on neither this page nor the page before
      // are disposed; loads and fills still running for them are cancelled. keepModId is the mod whose mod
      // page is open (-1 for none): its thumbnail is picture 0 of that page and is not disposed.
      public function setPageIds(ids:Array, keepModId:int = -1) : void
      {
         this.previousPageIds = this.currentPageIds;
         this.currentPageIds = {};
         for each(var id:* in ids)
         {
            this.currentPageIds[String(int(id))] = true;
         }
         if(keepModId >= 0)
         {
            this.currentPageIds[String(keepModId)] = true;
         }
         var key:String = null;
         for(key in this.images)
         {
            if(!this.isOnRecentPage(key))
            {
               this.disposeImage(this.images[key]);
               delete this.images[key];
            }
         }
         for(key in this.pending)
         {
            if(!this.isOnRecentPage(key))
            {
               this.cancelPending(int(key));
            }
         }
         for(var jobIndex:int = this.jobs.length - 1; jobIndex >= 0; jobIndex--)
         {
            var job:FillJob = this.jobs[jobIndex] as FillJob;
            if(!this.isOnRecentPage(String(job.modId)))
            {
               this.disposeJob(job);
               this.jobs.splice(jobIndex,1);
            }
         }
         for(key in this.encodedFailureReported)
         {
            if(!this.isOnRecentPage(key))
            {
               delete this.encodedFailureReported[key];
            }
         }
         for(key in this.bgraFailureReported)
         {
            if(!this.isOnRecentPage(key))
            {
               delete this.bgraFailureReported[key];
            }
         }
      }

      private function isOnRecentPage(key:String) : Boolean
      {
         // Pictures of the mod page have negative keys and are removed by disposeDetailImages.
         if(key.charAt(0) == "-")
         {
            return true;
         }
         return this.currentPageIds[key] === true || this.previousPageIds[key] === true;
      }

      private function disposeImage(image:Object) : void
      {
         if(image is BitmapData)
         {
            BitmapData(image).dispose();
         }
         else if(image is LoadedImage)
         {
            LoadedImage(image).dispose();
         }
      }

      private function disposeJob(job:FillJob) : void
      {
         if(job.bitmap != null)
         {
            job.bitmap.dispose();
            job.bitmap = null;
         }
      }

      // Removes the fill that is queued or running for the modId.
      private function cancelJob(modId:int) : void
      {
         for(var jobIndex:int = this.jobs.length - 1; jobIndex >= 0; jobIndex--)
         {
            var job:FillJob = this.jobs[jobIndex] as FillJob;
            if(job.modId == modId)
            {
               this.disposeJob(job);
               this.jobs.splice(jobIndex,1);
            }
         }
      }

      private function loadBgra(modId:int, data:String) : void
      {
         this.cancelJob(modId);
         var stage:String = "header";
         var width:int = 0;
         var height:int = 0;
         var pixels:ByteArray = null;
         try
         {
            var first:int = data.indexOf(",");
            var second:int = data.indexOf(",",first + 1);
            width = int(data.substring(0,first));
            height = int(data.substring(first + 1,second));
            if(first < 1 || second < 0 || width < 1 || height < 1 || width > MAX_SIDE || height > MAX_SIDE)
            {
               throw new Error("bad size header, first comma " + first + ", second " + second + ", size " + width + "x" + height);
            }
            stage = "base64";
            pixels = Base64Bytes.decode(data,second + 1);
            pixels.endian = Endian.BIG_ENDIAN;
            stage = "length";
            if(pixels.length != width * height * 4)
            {
               throw new Error("expected " + width * height * 4 + " bytes, got " + pixels.length);
            }
         }
         catch(failure:Error)
         {
            this.failBgra(modId,this.recordFailure("bgra",stage,failure));
            return;
         }
         var bitmap:BitmapData = null;
         if(!this.bitmapBroken)
         {
            bitmap = this.createBitmap(width,height);
         }
         if(bitmap != null && !this.setPixelsBroken)
         {
            if(this.fillWithSetPixels(bitmap,pixels,width,height))
            {
               this.bgraOkCount++;
               this.lastMethod = "setPixels";
               this.storeImage(modId,bitmap);
               return;
            }
         }
         if(bitmap != null && !(this.setPixel32Broken && this.setPixelBroken))
         {
            this.queueJob(modId,"pixels",width,height,pixels,bitmap);
            return;
         }
         if(bitmap != null)
         {
            bitmap.dispose();
         }
         this.queueJob(modId,"mosaic",width,height,pixels,null);
      }

      // Null, and bitmapBroken set, when the game throws on the constructor.
      private function createBitmap(width:int, height:int) : BitmapData
      {
         try
         {
            return new BitmapData(width,height,false,0);
         }
         catch(failure:Error)
         {
            this.bitmapBroken = true;
            this.recordFailure("bgra","newBitmap",failure);
         }
         return null;
      }

      // One setPixels call, then a read-back of nine pixels. Returns false and sets setPixelsBroken when
      // the call throws or the bitmap does not hold the sent pixels.
      private function fillWithSetPixels(bitmap:BitmapData, pixels:ByteArray, width:int, height:int) : Boolean
      {
         var stage:String = "setPixels";
         try
         {
            pixels.position = 0;
            bitmap.setPixels(new Rectangle(0,0,width,height),pixels);
            stage = "setPixels:verify";
            var problem:String = this.findPixelMismatch(bitmap,pixels,width,height);
            if(problem != "")
            {
               throw new Error(problem);
            }
         }
         catch(failure:Error)
         {
            this.setPixelsBroken = true;
            this.recordFailure("bgra",stage,failure);
            return false;
         }
         return true;
      }

      // Compares nine pixels of the bitmap with the ARGB bytes. Returns "" when they match, or when
      // getPixel throws (then verifyUnavailable is set and the writes cannot be checked).
      private function findPixelMismatch(bitmap:BitmapData, pixels:ByteArray, width:int, height:int) : String
      {
         if(this.verifyUnavailable)
         {
            return "";
         }
         var columns:Array = [0,int(width / 2),width - 1];
         var lines:Array = [0,int(height / 2),height - 1];
         try
         {
            for each(var sampleY:int in lines)
            {
               for each(var sampleX:int in columns)
               {
                  pixels.position = (sampleY * width + sampleX) * 4;
                  var expected:uint = pixels.readUnsignedInt() & 0xFFFFFF;
                  var actual:uint = bitmap.getPixel(sampleX,sampleY) & 0xFFFFFF;
                  if(actual != expected)
                  {
                     return "pixel " + sampleX + "," + sampleY + " expected 0x" + expected.toString(16) + " got 0x" + actual.toString(16);
                  }
               }
            }
         }
         catch(failure:Error)
         {
            this.verifyUnavailable = true;
            this.recordFailure("bgra","getPixel",failure);
         }
         return "";
      }

      private function queueJob(modId:int, kind:String, width:int, height:int, pixels:ByteArray, bitmap:BitmapData) : void
      {
         var job:FillJob = new FillJob();
         job.modId = modId;
         job.width = width;
         job.height = height;
         job.pixels = pixels;
         job.bitmap = bitmap;
         if(kind == "mosaic")
         {
            this.turnIntoMosaic(job);
         }
         this.jobs.push(job);
      }

      private function turnIntoMosaic(job:FillJob) : void
      {
         this.disposeJob(job);
         var columns:int = Math.min(MOSAIC_COLUMNS,job.width);
         var rows:int = Math.max(1,Math.min(job.height,Math.round(columns * job.height / job.width)));
         job.mosaic = new ThumbnailMosaic(job.width,job.height,columns,rows);
         job.row = 0;
      }

      // Returns true when the job is done, stored or failed.
      private function runJob(job:FillJob) : Boolean
      {
         if(job.mosaic != null)
         {
            return this.runMosaicRows(job);
         }
         return this.runPixelRows(job);
      }

      // Writes up to ROWS_PER_FRAME rows with setPixel32, or with setPixel when setPixel32 failed. When
      // the last row is written the result is read back; a mismatch counts as a failure of the method
      // and the job starts again with the next one.
      private function runPixelRows(job:FillJob) : Boolean
      {
         var locked:Boolean = false;
         try
         {
            job.bitmap.lock();
            locked = true;
         }
         catch(noLock:Error)
         {
            // lock() is only an optimisation.
         }
         var rowEnd:int = Math.min(job.row + ROWS_PER_FRAME,job.height);
         var method:String = "";
         while(job.row < rowEnd)
         {
            method = !this.setPixel32Broken ? "setPixel32" : (!this.setPixelBroken ? "setPixel" : "");
            if(method == "")
            {
               break;
            }
            job.pixels.position = job.row * job.width * 4;
            try
            {
               if(method == "setPixel32")
               {
                  for(var x32:int = 0; x32 < job.width; x32++)
                  {
                     job.bitmap.setPixel32(x32,job.row,job.pixels.readUnsignedInt());
                  }
               }
               else
               {
                  for(var x24:int = 0; x24 < job.width; x24++)
                  {
                     job.bitmap.setPixel(x24,job.row,job.pixels.readUnsignedInt() & 0xFFFFFF);
                  }
               }
            }
            catch(rowFailure:Error)
            {
               if(method == "setPixel32")
               {
                  this.setPixel32Broken = true;
               }
               else
               {
                  this.setPixelBroken = true;
               }
               this.recordFailure("bgra",method,rowFailure);
               continue;
            }
            job.method = method;
            job.row++;
         }
         if(locked)
         {
            try
            {
               job.bitmap.unlock();
            }
            catch(noUnlock:Error)
            {
               // Nothing was locked.
            }
         }
         if(method == "")
         {
            this.turnIntoMosaic(job);
            return false;
         }
         if(job.row < job.height)
         {
            return false;
         }
         var problem:String = this.findPixelMismatch(job.bitmap,job.pixels,job.width,job.height);
         if(problem != "")
         {
            if(job.method == "setPixel32")
            {
               this.setPixel32Broken = true;
            }
            else
            {
               this.setPixelBroken = true;
            }
            this.recordFailure("bgra",job.method + ":verify",new Error(problem));
            job.row = 0;
            return false;
         }
         this.bgraOkCount++;
         this.lastMethod = job.method;
         var bitmap:BitmapData = job.bitmap;
         job.bitmap = null;
         this.storeImage(job.modId,bitmap);
         return true;
      }

      // Averages up to MOSAIC_ROWS_PER_FRAME rows of cells.
      private function runMosaicRows(job:FillJob) : Boolean
      {
         var mosaic:ThumbnailMosaic = job.mosaic;
         var rowEnd:int = Math.min(job.row + MOSAIC_ROWS_PER_FRAME,mosaic.rows);
         while(job.row < rowEnd)
         {
            var top:int = int(job.row * job.height / mosaic.rows);
            var bottom:int = Math.max(top + 1,int((job.row + 1) * job.height / mosaic.rows));
            for(var column:int = 0; column < mosaic.columns; column++)
            {
               var left:int = int(column * job.width / mosaic.columns);
               var right:int = Math.max(left + 1,int((column + 1) * job.width / mosaic.columns));
               var red:int = 0;
               var green:int = 0;
               var blue:int = 0;
               for(var y:int = top; y < bottom; y++)
               {
                  job.pixels.position = (y * job.width + left) * 4;
                  for(var x:int = left; x < right; x++)
                  {
                     var argb:uint = job.pixels.readUnsignedInt();
                     red += (argb >> 16) & 0xFF;
                     green += (argb >> 8) & 0xFF;
                     blue += argb & 0xFF;
                  }
               }
               var count:int = (right - left) * (bottom - top);
               mosaic.cells[job.row * mosaic.columns + column] = (int(red / count) << 16) | (int(green / count) << 8) | int(blue / count);
            }
            job.row++;
         }
         if(job.row < mosaic.rows)
         {
            return false;
         }
         this.bgraOkCount++;
         this.lastMethod = "mosaic";
         this.storeImage(job.modId,mosaic);
         return true;
      }

      private function loadEncoded(modId:int, data:String) : void
      {
         this.cancelPending(modId);
         this.cancelJob(modId);
         var bytes:ByteArray = null;
         try
         {
            bytes = Base64Bytes.decode(data);
         }
         catch(failure:Error)
         {
            this.failEncoded(modId,this.recordFailure("encoded","base64",failure));
            return;
         }
         if(bytes.length == 0)
         {
            this.failEncoded(modId,this.noteFailure("encoded","base64","no bytes after decoding"));
            return;
         }
         var load:PendingLoad = new PendingLoad();
         load.modId = modId;
         load.bytes = bytes;
         load.loader = new Loader();
         load.timer = new Timer(LOAD_TIMEOUT_MS,1);
         load.loader.contentLoaderInfo.addEventListener(Event.COMPLETE,this.onLoadComplete);
         load.loader.contentLoaderInfo.addEventListener(IOErrorEvent.IO_ERROR,this.onLoadError);
         load.timer.addEventListener(TimerEvent.TIMER_COMPLETE,this.onLoadTimeout);
         this.pending[String(modId)] = load;
         this.pendingByEventTarget[load.loader.contentLoaderInfo] = load;
         this.pendingByEventTarget[load.timer] = load;
         load.timer.start();
         try
         {
            load.loader.loadBytes(bytes);
         }
         catch(failure:Error)
         {
            this.cancelPending(modId);
            this.failEncoded(modId,this.recordFailure("encoded","loadBytes",failure));
         }
      }

      private function onLoadComplete(event:Event) : void
      {
         var load:PendingLoad = this.pendingByEventTarget[event.target] as PendingLoad;
         if(load == null)
         {
            return;
         }
         var modId:int = load.modId;
         var loaded:LoadedImage = null;
         var reason:String = "";
         try
         {
            var content:DisplayObject = load.loader.content;
            if(content == null)
            {
               reason = this.noteFailure("encoded","content","loader.content is null");
            }
            else if(!(content.width > 0) || !(content.height > 0))
            {
               reason = this.noteFailure("encoded","content","content " + String(content) + " has size " + content.width + "x" + content.height);
            }
            else
            {
               loaded = new LoadedImage(load.bytes,load.loader,content,content.width,content.height);
            }
         }
         catch(failure:Error)
         {
            loaded = null;
            reason = this.recordFailure("encoded","content",failure);
         }
         // The Loader keeps the content; cancelPending would unload it.
         this.cancelPending(modId,loaded != null);
         if(loaded == null)
         {
            this.encodedContentFailedCount++;
            this.failEncoded(modId,reason);
            return;
         }
         this.encodedOkCount++;
         this.lastMethod = "encoded";
         this.storeImage(modId,loaded);
      }

      private function onLoadError(event:Event) : void
      {
         var load:PendingLoad = this.pendingByEventTarget[event.target] as PendingLoad;
         if(load == null)
         {
            return;
         }
         var detail:String = event is IOErrorEvent ? IOErrorEvent(event).text : String(event);
         this.cancelPending(load.modId);
         this.failEncoded(load.modId,this.noteFailure("encoded","ioError",detail));
      }

      private function onLoadTimeout(event:TimerEvent) : void
      {
         var load:PendingLoad = this.pendingByEventTarget[event.target] as PendingLoad;
         if(load == null)
         {
            return;
         }
         this.cancelPending(load.modId);
         this.failEncoded(load.modId,this.noteFailure("encoded","timeout","no complete or error event within " + LOAD_TIMEOUT_MS + " ms"));
      }

      // Stops the load of the modId without reporting a failure. With keepLoaded the Loader is neither
      // closed nor unloaded, because a LoadedImage now owns it.
      private function cancelPending(modId:int, keepLoaded:Boolean = false) : void
      {
         var key:String = String(modId);
         var load:PendingLoad = this.pending[key] as PendingLoad;
         if(load == null)
         {
            return;
         }
         delete this.pending[key];
         delete this.pendingByEventTarget[load.loader.contentLoaderInfo];
         delete this.pendingByEventTarget[load.timer];
         load.timer.stop();
         load.timer.removeEventListener(TimerEvent.TIMER_COMPLETE,this.onLoadTimeout);
         load.loader.contentLoaderInfo.removeEventListener(Event.COMPLETE,this.onLoadComplete);
         load.loader.contentLoaderInfo.removeEventListener(IOErrorEvent.IO_ERROR,this.onLoadError);
         if(keepLoaded)
         {
            return;
         }
         try
         {
            load.loader.close();
         }
         catch(notLoading:Error)
         {
            // close() throws when the load already finished.
         }
         try
         {
            load.loader.unload();
         }
         catch(notLoaded:Error)
         {
            // unload() has nothing to remove after a failed or cancelled load.
         }
      }

      private function failEncoded(modId:int, reason:String) : void
      {
         this.encodedFailedCount++;
         this.reportFailure(modId,this.encodedFailureReported,reason);
      }

      private function failBgra(modId:int, reason:String) : void
      {
         this.bgraFailedCount++;
         this.reportFailure(modId,this.bgraFailureReported,reason);
      }

      private function reportFailure(modId:int, reported:Object, reason:String) : void
      {
         var key:String = String(modId);
         if(reported[key] === true)
         {
            return;
         }
         reported[key] = true;
         if(modId < 0)
         {
            this.detailFailedCount++;
            if(this.onFailed != null)
            {
               this.onFailed(detailModId(modId),"detail:" + reason);
            }
            return;
         }
         if(this.onFailed != null)
         {
            this.onFailed(modId,reason);
         }
      }

      // Adds "group:stage: error" to the failure texts of the stage (3 distinct texts per stage) and
      // returns it.
      private function recordFailure(group:String, stage:String, failure:*) : String
      {
         var detail:String = String(failure);
         if(failure is Error)
         {
            var error:Error = Error(failure);
            detail = error.name + "(" + error.errorID + "): " + error.message;
         }
         return this.noteFailure(group,stage,detail);
      }

      private function noteFailure(group:String, stage:String, detail:String) : String
      {
         var text:String = group + ":" + stage + ": " + detail;
         if(text.length > MAX_FAILURE_LENGTH)
         {
            text = text.substr(0,MAX_FAILURE_LENGTH);
         }
         var key:String = group + ":" + stage;
         var texts:Array = this.failureTexts[key] as Array;
         if(texts == null)
         {
            texts = [];
            this.failureTexts[key] = texts;
            this.failureStages.push(key);
         }
         if(texts.length < MAX_FAILURE_TEXTS && texts.indexOf(text) < 0)
         {
            texts.push(text);
         }
         trace("thumbnail failure",text);
         return text;
      }

      private function storeImage(modId:int, image:Object) : void
      {
         var key:String = String(modId);
         this.cancelPending(modId);
         var previous:Object = this.images[key];
         this.images[key] = image;
         if(previous != null)
         {
            this.disposeImage(previous);
         }
         if(modId < 0)
         {
            this.detailOkCount++;
            if(this.onDetailChanged != null)
            {
               this.onDetailChanged(detailModId(modId),detailIndex(modId));
            }
            return;
         }
         if(this.onChanged != null)
         {
            this.onChanged(modId);
         }
      }
   }
}

import flash.display.BitmapData;
import flash.display.Loader;
import flash.utils.ByteArray;
import flash.utils.Timer;

class PendingLoad
{

   public var modId:int = 0;

   // The decoded file, kept for the LoadedImage.
   public var bytes:ByteArray = null;

   public var loader:Loader = null;

   public var timer:Timer = null;

   public function PendingLoad()
   {
      super();
   }
}

// A "bgra" thumbnail that is written over several frames: into bitmap pixel by pixel, or, when mosaic
// is set, into the cells of the mosaic.
class FillJob
{

   public var modId:int = 0;

   public var width:int = 0;

   public var height:int = 0;

   // The ARGB bytes of the whole picture.
   public var pixels:ByteArray = null;

   public var bitmap:BitmapData = null;

   public var mosaic:ThumbnailMosaic = null;

   // Next row of pixels, or of cells for a mosaic.
   public var row:int = 0;

   // "setPixel32" or "setPixel": what the last written row used.
   public var method:String = "";

   public function FillJob()
   {
      super();
   }
}

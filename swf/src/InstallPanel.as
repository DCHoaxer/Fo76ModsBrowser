package
{
   import Styles.ModText;
   import Styles.WitcherOrnament;
   import Styles.WitcherTheme;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.geom.Rectangle;
   import flash.text.TextField;

   // The install overlay of the mod page. A dark layer covers the two panels of the mod page and a framed
   // panel in the same style stands in the middle. It has two views:
   //  - the file list: files of the mod (MAIN, OPTIONAL, UPDATE) for a Premium account, or a muted line
   //    saying why nothing can be installed, and an Uninstall row when the mod is installed;
   //  - the progress of the install: stage text, a bar while downloading, the result.
   // The window owns the key and mouse handling and the actions; this class keeps the data and draws.
   // The window hit-tests by coordinates, so nothing here has mouse handling.
   public class InstallPanel extends Sprite
   {

      public static const KIND_FILE:String = "file";

      public static const KIND_UNINSTALL:String = "uninstall";

      // Hint plate ids; the window runs the action.
      public static const HINT_ACTIVATE:String = "activate";

      public static const HINT_CANCEL:String = "cancel";

      public static const HINT_CLOSE:String = "close";

      public static const HINT_FILES:String = "files";

      // Nexus file categories in list order, and the text keys of their labels. Other categories are shown as
      // Nexus sends them.
      private static const CATEGORY_ORDER:Array = ["MAIN","OPTIONAL","UPDATE"];

      private static const CATEGORY_TEXT_KEYS:Array = ["install_category_main","install_category_optional","install_category_update"];

      private static const DIM_ALPHA:Number = 0.6;

      private static const COLUMN_FIELDS:int = 4;

      private var dim:Shape = new Shape();

      private var panelShape:Shape = new Shape();

      private var rowShape:Shape = new Shape();

      private var barShape:Shape = new Shape();

      private var frame:Shape = new Shape();

      private var hintRow:HintRow = new HintRow();

      private var titleField:TextField = null;

      private var noteField:TextField = null;

      private var messageField:TextField = null;

      private var statusField:TextField = null;

      private var detailField:TextField = null;

      // One array of COLUMN_FIELDS fields per visible row: name, category, version, size.
      private var rowFields:Array = [];

      private var modIdValue:int = -1;

      private var modName:String = "";

      private var canDownload:Boolean = true;

      // False when no Nexus account is logged in; picks the text shown when canDownload is false.
      private var loggedIn:Boolean = false;

      private var filesLoaded:Boolean = false;

      private var errorText:String = "";

      private var fileEntries:Array = [];

      // The installed entry of the mod from setInstallState, or null.
      private var installedEntry:Object = null;

      private var rows:Array = [];

      private var selectedIndex:int = -1;

      private var topRow:int = 0;

      private var visibleRows:int = 1;

      // The last setProgress object while the progress view shows, otherwise null.
      private var progress:Object = null;

      private var cancelRequested:Boolean = false;

      private var gamepadMode:Boolean = false;

      // Geometry in the coordinates of this object, set by layout.
      private var areaWidth:Number = 0;

      private var areaHeight:Number = 0;

      private var d:Number = 1;

      private var panelRect:Rectangle = new Rectangle();

      private var rowRects:Array = [];

      private var rowIndexes:Array = [];

      public function InstallPanel()
      {
         super();
         this.mouseEnabled = false;
         this.mouseChildren = false;
         this.visible = false;
         this.addChild(this.dim);
         this.addChild(this.panelShape);
         this.addChild(this.rowShape);
         this.addChild(this.barShape);
         this.addChild(this.frame);
         this.titleField = ModText.createField(this,"install_title"," ",WitcherTheme.PAGE_TITLE);
         this.noteField = ModText.createField(this,"install_note"," ",WitcherTheme.TEXT_NORMAL,"left",true);
         this.messageField = ModText.createField(this,"install_message"," ",WitcherTheme.TEXT_NORMAL,"left",true);
         this.statusField = ModText.createField(this,"install_status"," ",WitcherTheme.FOUND_TEXT,"left",true);
         this.detailField = ModText.createField(this,"install_detail"," ",WitcherTheme.TEXT_NORMAL,"left",true);
         this.addChild(this.hintRow);
      }

      public function get modId() : int
      {
         return this.modIdValue;
      }

      // True from the first progress event until it reports done, error or cancelled.
      public function get isRunning() : Boolean
      {
         return this.progress != null && InstallPanel.isRunningStage(String(this.progress.stage));
      }

      public function get isCancelRequested() : Boolean
      {
         return this.cancelRequested;
      }

      // True while the progress view replaces the file list.
      public function get showsProgress() : Boolean
      {
         return this.progress != null;
      }

      public function get selectedRow() : Object
      {
         return this.selectedIndex >= 0 && this.selectedIndex < this.rows.length ? this.rows[this.selectedIndex] as Object : null;
      }

      public function get stageName() : String
      {
         return this.progress != null ? String(this.progress.stage) : "none";
      }

      public static function isRunningStage(stage:String) : Boolean
      {
         return stage == "download" || stage == "extract" || stage == "install";
      }

      // width and height are the size of the area the two panels of the mod page fill; scale is the scale
      // of the mod page.
      public function layout(width:Number, height:Number, scale:Number) : void
      {
         this.areaWidth = width;
         this.areaHeight = height;
         this.d = scale;
         var margin:Number = Math.round(20 * scale);
         var panelWidth:Number = Math.min(width - margin * 2,Math.round(860 * scale));
         var panelHeight:Number = Math.min(height - margin * 2,Math.round(620 * scale));
         this.panelRect = new Rectangle(Math.round((width - panelWidth) / 2),Math.round((height - panelHeight) / 2),panelWidth,panelHeight);
         this.redraw();
      }

      // Starts the overlay for a mod: file list not loaded yet, progress view dropped.
      public function open(modId:int, name:String, entry:Object, loggedIn:Boolean) : void
      {
         this.loggedIn = loggedIn;
         this.modIdValue = modId;
         this.modName = name;
         this.installedEntry = entry;
         this.canDownload = true;
         this.filesLoaded = false;
         this.errorText = "";
         this.fileEntries = [];
         this.rows = [];
         this.selectedIndex = -1;
         this.topRow = 0;
         this.progress = null;
         this.cancelRequested = false;
         this.redraw();
      }

      // Drops the data of the mod when the overlay closes.
      public function reset() : void
      {
         this.modIdValue = -1;
         this.progress = null;
         this.cancelRequested = false;
         this.rows = [];
         this.selectedIndex = -1;
      }

      // info: the setModFiles object of the open mod.
      public function setFiles(info:Object) : void
      {
         this.canDownload = info.canDownload === true;
         this.errorText = info.error != null ? String(info.error) : "";
         this.fileEntries = info.files is Array ? info.files as Array : [];
         this.filesLoaded = true;
         this.buildRows();
         this.redraw();
      }

      // The plugin cannot answer the file request (native function missing or throwing).
      public function setFilesError(text:String) : void
      {
         this.filesLoaded = true;
         this.errorText = text;
         this.fileEntries = [];
         this.buildRows();
         this.redraw();
      }

      // entry: the installed entry of the open mod, or null when it is not installed.
      public function setInstalledEntry(entry:Object) : void
      {
         this.installedEntry = entry;
         if(this.filesLoaded)
         {
            this.buildRows();
         }
         this.redraw();
      }

      // Shows the progress view with a stage the window set itself, before the plugin's first event.
      public function beginProgress(stage:String) : void
      {
         this.progress = {"stage":stage,"received":0,"total":0,"error":"","skipped":[],"archives":[]};
         this.cancelRequested = false;
         this.redraw();
      }

      // info: the setInstallProgress object of the open mod.
      public function setProgress(info:Object) : void
      {
         this.progress = info;
         if(!this.isRunning)
         {
            this.cancelRequested = false;
         }
         this.redraw();
      }

      // The install error of a native function that is missing or throws.
      public function setProgressError(text:String) : void
      {
         this.progress = {"stage":"error","received":0,"total":0,"error":text,"skipped":[],"archives":[]};
         this.cancelRequested = false;
         this.redraw();
      }

      // The cancel request was sent; the progress view says so until the plugin reports cancelled.
      public function markCancelRequested() : void
      {
         this.cancelRequested = true;
         this.redraw();
      }

      // Draws the overlay again after the texts changed.
      public function refreshTexts() : void
      {
         this.redraw();
      }

      // Back from a finished install to the file list.
      public function showFiles() : void
      {
         if(this.isRunning)
         {
            return;
         }
         this.progress = null;
         this.redraw();
      }

      public function setGamepadMode(value:Boolean) : void
      {
         if(value == this.gamepadMode)
         {
            return;
         }
         this.gamepadMode = value;
         this.hintRow.padGlyphs = value;
         this.redraw();
      }

      public function setPulseAlpha(value:Number) : void
      {
         this.frame.alpha = value;
      }

      // Moves the selection to the next (1) or previous (-1) row the user can choose.
      public function moveSelection(step:int) : void
      {
         if(this.progress != null || this.rows.length == 0)
         {
            return;
         }
         var index:int = this.selectedIndex;
         do
         {
            index += step;
         }
         while(index >= 0 && index < this.rows.length && !InstallPanel.isSelectable(this.rows[index] as Object));
         if(index < 0 || index >= this.rows.length)
         {
            return;
         }
         this.selectedIndex = index;
         this.redraw();
      }

      public function selectRow(index:int) : void
      {
         if(this.progress != null || index == this.selectedIndex || index < 0 || index >= this.rows.length || !InstallPanel.isSelectable(this.rows[index] as Object))
         {
            return;
         }
         this.selectedIndex = index;
         this.redraw();
      }

      // Index into the rows of the row under a point given in the coordinates of this object, or -1.
      public function rowIndexAt(localX:Number, localY:Number) : int
      {
         for(var i:int = 0; i < this.rowRects.length; i++)
         {
            if((this.rowRects[i] as Rectangle).contains(localX,localY))
            {
               return int(this.rowIndexes[i]);
            }
         }
         return -1;
      }

      public function containsPoint(localX:Number, localY:Number) : Boolean
      {
         return this.panelRect.contains(localX,localY);
      }

      // The action id of the hint plate under a point, or "".
      public function hintIdAt(localX:Number, localY:Number) : String
      {
         return this.hintRow.idAt(localX - this.hintRow.x,localY - this.hintRow.y);
      }

      private static function isSelectable(row:Object) : Boolean
      {
         return row.kind == KIND_FILE || row.kind == KIND_UNINSTALL;
      }

      // Files in the order MAIN, OPTIONAL, UPDATE, then every other category in the order received.
      private function sortFiles(files:Array) : Array
      {
         var buckets:Array = [[],[],[],[]];
         for each(var file:* in files)
         {
            var rank:int = CATEGORY_ORDER.indexOf(String(file.category).toUpperCase());
            (buckets[rank >= 0 ? rank : 3] as Array).push(file);
         }
         return buckets[0].concat(buckets[1],buckets[2],buckets[3]);
      }

      private function buildRows() : void
      {
         var keep:int = this.selectedIndex;
         this.rows = [];
         var installedFileId:int = this.installedEntry != null ? int(Number(this.installedEntry.fileId) || 0) : -1;
         for each(var file:* in this.canDownload ? this.sortFiles(this.fileEntries) : [])
         {
            var fileId:int = int(Number(file.fileId) || 0);
            this.rows.push({
               "kind":KIND_FILE,
               "name":String(file.name),
               "category":String(file.category).toUpperCase(),
               "version":file.version != null ? String(file.version) : "",
               "sizeBytes":Number(file.sizeBytes) || 0,
               "fileId":fileId,
               "installed":fileId == installedFileId
            });
         }
         if(this.installedEntry != null)
         {
            this.rows.push({"kind":KIND_UNINSTALL});
         }
         if(keep < 0 || keep >= this.rows.length || !InstallPanel.isSelectable(this.rows[keep] as Object))
         {
            keep = -1;
            for(var i:int = 0; i < this.rows.length; i++)
            {
               if(InstallPanel.isSelectable(this.rows[i] as Object))
               {
                  keep = i;
                  break;
               }
            }
         }
         this.selectedIndex = keep;
         this.topRow = 0;
      }

      private function growRowPool(count:int) : void
      {
         while(this.rowFields.length < count)
         {
            var index:int = this.rowFields.length;
            this.rowFields.push([
               ModText.createField(this,"install_row_name_" + index," ",WitcherTheme.FOUND_TEXT),
               ModText.createField(this,"install_row_category_" + index," ",WitcherTheme.TEXT_NORMAL),
               ModText.createField(this,"install_row_version_" + index," ",WitcherTheme.TEXT_NORMAL),
               ModText.createField(this,"install_row_size_" + index," ",WitcherTheme.TEXT_NORMAL,"right")
            ]);
         }
      }

      private function redraw() : void
      {
         if(this.areaWidth == 0)
         {
            return;
         }
         var d:Number = this.d;
         this.dim.graphics.clear();
         this.dim.graphics.beginFill(WitcherTheme.DIM_LAYER,DIM_ALPHA);
         this.dim.graphics.drawRect(0,0,this.areaWidth,this.areaHeight);
         this.dim.graphics.endFill();
         var p:Rectangle = this.panelRect;
         var g:* = this.panelShape.graphics;
         g.clear();
         WitcherOrnament.framedPanel(g,p.x,p.y,p.width,p.height,Math.max(3,Math.round(6 * d)),WitcherTheme.PAGE_CENTER,WitcherTheme.PAGE_EDGE,WitcherTheme.PAGE_BORDER);
         var pad:Number = Math.round(26 * d);
         var innerWidth:Number = p.width - pad * 2;
         var titleSize:Number = Math.max(12,Math.round(24 * d));
         var titleLineH:Number = ModText.lineHeight(titleSize);
         var titleY:Number = p.y + Math.round(20 * d);
         ModText.setSize(this.titleField,titleSize,WitcherTheme.PAGE_TITLE);
         ModText.place(this.titleField,p.x + pad - 2,titleY,innerWidth + 4,titleLineH);
         ModText.setFittedText(this.titleField,Texts.get("install_title",this.modName),WitcherTheme.PAGE_TITLE);
         var underlineY:Number = titleY + titleLineH + Math.round(4 * d);
         g.beginFill(WitcherTheme.PAGE_BORDER,0.8);
         g.drawRect(p.x + pad,underlineY,innerWidth,2);
         g.endFill();
         var contentTop:Number = underlineY + Math.round(18 * d);
         var hintSize:Number = Math.max(10,Math.round(17 * d));
         var hintCenterY:Number = p.y + p.height - Math.round(40 * d);
         var contentBottom:Number = hintCenterY - hintSize * 0.9 - Math.round(16 * d);
         this.rowShape.graphics.clear();
         this.barShape.graphics.clear();
         this.frame.graphics.clear();
         this.rowRects = [];
         this.rowIndexes = [];
         if(this.progress != null)
         {
            this.hideListFields();
            this.drawProgress(p.x + pad,contentTop,innerWidth);
         }
         else
         {
            this.statusField.visible = false;
            this.detailField.visible = false;
            this.drawList(p.x + pad,contentTop,innerWidth,contentBottom);
         }
         this.drawHints(hintSize,hintCenterY);
      }

      private function hideListFields() : void
      {
         this.noteField.visible = false;
         this.messageField.visible = false;
         for each(var fields:Array in this.rowFields)
         {
            for each(var field:TextField in fields)
            {
               field.visible = false;
            }
         }
      }

      private function drawList(left:Number, top:Number, width:Number, bottom:Number) : void
      {
         var d:Number = this.d;
         var textSize:Number = Math.max(11,Math.round(20 * d));
         var lineH:Number = ModText.lineHeight(textSize);
         var y:Number = top;
         this.noteField.visible = this.filesLoaded && !this.canDownload;
         if(this.noteField.visible)
         {
            ModText.setSize(this.noteField,textSize,WitcherTheme.TEXT_NORMAL);
            ModText.place(this.noteField,left - 2,y,width + 4,lineH);
            ModText.setText(this.noteField,Texts.get(this.loggedIn ? "install_no_premium" : "install_not_logged_in"),WitcherTheme.TEXT_NORMAL);
            this.noteField.height = Math.ceil(this.noteField.textHeight) + 4;
            y += this.noteField.height + Math.round(10 * d);
         }
         var message:String = "";
         var messageColor:uint = WitcherTheme.TEXT_NORMAL;
         if(!this.filesLoaded)
         {
            message = Texts.get("status_loading");
         }
         else if(this.errorText != "")
         {
            message = this.errorText;
            messageColor = WitcherTheme.ERROR;
         }
         else if(this.rows.length == 0 && this.canDownload)
         {
            message = Texts.get("install_no_files");
         }
         this.messageField.visible = message != "";
         if(message != "")
         {
            ModText.setSize(this.messageField,textSize,messageColor);
            ModText.place(this.messageField,left - 2,y,width + 4,lineH);
            ModText.setText(this.messageField,message,messageColor);
            this.messageField.height = Math.ceil(this.messageField.textHeight) + 4;
            y += this.messageField.height + Math.round(10 * d);
         }
         var rowHeight:Number = Math.round(46 * d);
         this.visibleRows = Math.max(1,int((bottom - y) / rowHeight));
         if(this.selectedIndex >= 0)
         {
            if(this.selectedIndex < this.topRow)
            {
               this.topRow = this.selectedIndex;
            }
            else if(this.selectedIndex >= this.topRow + this.visibleRows)
            {
               this.topRow = this.selectedIndex - this.visibleRows + 1;
            }
         }
         this.topRow = Math.max(0,Math.min(Math.max(0,this.rows.length - this.visibleRows),this.topRow));
         this.growRowPool(this.visibleRows);
         var scrollSpace:Number = this.rows.length > this.visibleRows ? Math.round(18 * d) : 0;
         var rowWidth:Number = width - scrollSpace;
         var sizeWidth:Number = Math.round(110 * d);
         var versionWidth:Number = Math.round(170 * d);
         var categoryWidth:Number = Math.round(130 * d);
         var inset:Number = Math.round(12 * d);
         var sizeX:Number = left + rowWidth - inset - sizeWidth;
         var versionX:Number = sizeX - versionWidth;
         var categoryX:Number = versionX - categoryWidth;
         var g:* = this.rowShape.graphics;
         var f:* = this.frame.graphics;
         for(var i:int = 0; i < this.rowFields.length; i++)
         {
            var fields:Array = this.rowFields[i] as Array;
            var index:int = this.topRow + i;
            if(i >= this.visibleRows || index >= this.rows.length)
            {
               for each(var hidden:TextField in fields)
               {
                  hidden.visible = false;
               }
               continue;
            }
            var row:Object = this.rows[index] as Object;
            var rowY:Number = y + i * rowHeight;
            var selectable:Boolean = InstallPanel.isSelectable(row);
            var selected:Boolean = index == this.selectedIndex;
            if(selectable)
            {
               this.rowRects.push(new Rectangle(left,rowY,rowWidth,rowHeight));
               this.rowIndexes.push(index);
            }
            if(selected)
            {
               g.beginFill(WitcherTheme.FILTER_TINT,0.5);
               g.drawRect(left,rowY,rowWidth,rowHeight);
               g.endFill();
               WitcherOrnament.selectionFrame(f,left - 2,rowY - 2,rowWidth + 4,rowHeight + 4,WitcherTheme.SELECTION);
            }
            if(row.kind == KIND_UNINSTALL && i > 0)
            {
               g.beginFill(WitcherTheme.ROW_LINE,1);
               g.drawRect(left,rowY - 1,rowWidth,2);
               g.endFill();
            }
            var nameColor:uint = selected ? WitcherTheme.FILTER_SELECTED_TEXT : WitcherTheme.FOUND_TEXT;
            var detailColor:uint = selected ? WitcherTheme.FILTER_SELECTED_TEXT : WitcherTheme.TEXT_NORMAL;
            var textY:Number = rowY + (rowHeight - lineH) / 2;
            var nameField:TextField = fields[0] as TextField;
            var hasColumns:Boolean = row.kind == KIND_FILE;
            var nameRight:Number = hasColumns ? categoryX : left + rowWidth - inset;
            ModText.setSize(nameField,textSize,nameColor);
            ModText.place(nameField,left + inset - 2,textY,nameRight - left - inset - Math.round(8 * d),lineH);
            ModText.setFittedText(nameField,this.rowName(row),nameColor);
            nameField.visible = true;
            var categoryField:TextField = fields[1] as TextField;
            var versionField:TextField = fields[2] as TextField;
            var sizeField:TextField = fields[3] as TextField;
            categoryField.visible = hasColumns;
            versionField.visible = hasColumns;
            sizeField.visible = hasColumns;
            if(hasColumns)
            {
               ModText.setSize(categoryField,textSize,detailColor);
               ModText.place(categoryField,categoryX - 2,textY,categoryWidth,lineH);
               ModText.setFittedText(categoryField,InstallPanel.categoryText(String(row.category)),detailColor);
               ModText.setSize(versionField,textSize,detailColor);
               ModText.place(versionField,versionX - 2,textY,versionWidth - Math.round(8 * d),lineH);
               ModText.setFittedText(versionField,String(row.version) != "" ? "v" + String(row.version) : "-",detailColor);
            }
            if(sizeField.visible)
            {
               ModText.setSize(sizeField,textSize,detailColor);
               ModText.place(sizeField,sizeX - 2,textY,sizeWidth + 4,lineH);
               ModText.setText(sizeField,ModText.formatFileSize(Number(row.sizeBytes) / 1024),detailColor);
            }
         }
         if(this.rows.length > this.visibleRows)
         {
            var trackHeight:Number = this.visibleRows * rowHeight;
            var thumbHeight:Number = Math.max(rowHeight,trackHeight * this.visibleRows / this.rows.length);
            var thumbY:Number = y + (trackHeight - thumbHeight) * this.topRow / (this.rows.length - this.visibleRows);
            WitcherOrnament.scrollThumb(g,left + width - Math.round(10 * d),y,trackHeight,thumbY,thumbHeight,Math.max(5,Math.round(8 * d)));
         }
      }

      private function rowName(row:Object) : String
      {
         if(row.kind == KIND_UNINSTALL)
         {
            return Texts.get("hint_uninstall");
         }
         return row.installed === true ? Texts.get("install_file_installed",String(row.name)) : String(row.name);
      }

      // The label of an upper-case Nexus file category; categories without a text key are shown as received.
      private static function categoryText(category:String) : String
      {
         var rank:int = CATEGORY_ORDER.indexOf(category);
         return rank >= 0 ? Texts.get(String(CATEGORY_TEXT_KEYS[rank])) : category;
      }

      private function drawProgress(left:Number, top:Number, width:Number) : void
      {
         var d:Number = this.d;
         var stage:String = String(this.progress.stage);
         var textSize:Number = Math.max(11,Math.round(22 * d));
         var smallSize:Number = Math.max(10,Math.round(19 * d));
         var statusColor:uint = WitcherTheme.FOUND_TEXT;
         var statusText:String = "";
         var detailText:String = "";
         var ratio:Number = 0;
         var showBar:Boolean = this.isRunning;
         var received:Number = Number(this.progress.received) || 0;
         var total:Number = Number(this.progress.total) || 0;
         if(stage == "download" && total > 0)
         {
            ratio = Math.max(0,Math.min(1,received / total));
         }
         else if(stage == "extract" || stage == "install")
         {
            ratio = 1;
         }
         if(this.cancelRequested && this.isRunning)
         {
            statusText = Texts.get("install_cancelling");
            statusColor = WitcherTheme.TEXT_NORMAL;
         }
         else if(stage == "download")
         {
            if(total > 0)
            {
               statusText = Texts.get("install_downloading",Math.floor(ratio * 100),InstallPanel.formatMegabytes(received),InstallPanel.formatMegabytes(total));
            }
            else
            {
               statusText = Texts.get("install_downloading_unknown",InstallPanel.formatMegabytes(received));
            }
         }
         else if(stage == "extract")
         {
            statusText = Texts.get("install_extracting");
         }
         else if(stage == "install")
         {
            statusText = Texts.get("install_installing");
         }
         else if(stage == "done")
         {
            var archives:Array = this.progress.archives is Array ? this.progress.archives as Array : [];
            statusText = archives.length > 0 ? Texts.get("install_done_files",archives.join(", ")) : Texts.get("install_done");
            var skipped:Array = this.progress.skipped is Array ? this.progress.skipped as Array : [];
            detailText = skipped.length > 0 ? Texts.get("install_skipped",skipped.join(", ")) : "";
         }
         else if(stage == "cancelled")
         {
            statusText = Texts.get("install_cancelled");
            statusColor = WitcherTheme.TEXT_NORMAL;
         }
         else
         {
            var errorText:String = this.progress.error != null ? String(this.progress.error) : "";
            statusText = errorText != "" ? errorText : Texts.get("install_failed");
            statusColor = WitcherTheme.ERROR;
         }
         var y:Number = top;
         this.statusField.visible = true;
         ModText.setSize(this.statusField,textSize,statusColor);
         ModText.place(this.statusField,left - 2,y,width + 4,ModText.lineHeight(textSize));
         ModText.setText(this.statusField,statusText,statusColor);
         this.statusField.height = Math.ceil(this.statusField.textHeight) + 4;
         y += this.statusField.height + Math.round(14 * d);
         if(showBar)
         {
            var barHeight:Number = Math.max(10,Math.round(18 * d));
            var g:* = this.barShape.graphics;
            g.beginFill(WitcherTheme.IMAGE_BACKGROUND,1);
            g.drawRect(left,y,width,barHeight);
            g.endFill();
            WitcherOrnament.outline(g,left,y,width,barHeight,WitcherTheme.PAGE_BORDER,1);
            g.beginFill(WitcherTheme.SELECTION,1);
            g.drawRect(left + 2,y + 2,Math.round((width - 4) * ratio),barHeight - 4);
            g.endFill();
            y += barHeight + Math.round(14 * d);
         }
         this.detailField.visible = detailText != "";
         if(detailText != "")
         {
            ModText.setSize(this.detailField,smallSize,WitcherTheme.TEXT_NORMAL);
            ModText.place(this.detailField,left - 2,y,width + 4,ModText.lineHeight(smallSize));
            ModText.setText(this.detailField,detailText,WitcherTheme.TEXT_NORMAL);
            this.detailField.height = Math.ceil(this.detailField.textHeight) + 4;
         }
      }

      private function drawHints(size:Number, centerY:Number) : void
      {
         var entries:Array = [];
         if(this.progress != null)
         {
            if(this.isRunning && !this.cancelRequested)
            {
               entries.push(this.gamepadMode ? ["B",Texts.get("hint_cancel"),HINT_CANCEL] : ["C",Texts.get("hint_cancel"),HINT_CANCEL]);
            }
            else if(this.isRunning)
            {
               entries.push(this.gamepadMode ? ["B",Texts.get("hint_close"),HINT_CLOSE] : ["Esc",Texts.get("hint_close"),HINT_CLOSE]);
            }
            else
            {
               entries.push(this.gamepadMode ? ["A",Texts.get("hint_files"),HINT_FILES] : ["Enter",Texts.get("hint_files"),HINT_FILES]);
               entries.push(this.gamepadMode ? ["B",Texts.get("hint_close"),HINT_CLOSE] : ["Esc",Texts.get("hint_close"),HINT_CLOSE]);
            }
         }
         else
         {
            var row:Object = this.selectedRow;
            if(row != null)
            {
               if(!this.gamepadMode)
               {
                  entries.push([Texts.get("hint_key_up_down"),Texts.get("hint_select")]);
               }
               entries.push([this.gamepadMode ? "A" : "Enter",Texts.get(row.kind == KIND_UNINSTALL ? "hint_uninstall" : "hint_install"),HINT_ACTIVATE]);
            }
            entries.push(this.gamepadMode ? ["B",Texts.get("hint_close"),HINT_CLOSE] : ["Esc",Texts.get("hint_close"),HINT_CLOSE]);
         }
         var width:Number = this.hintRow.setHints(entries,size);
         this.hintRow.x = this.panelRect.x + Math.round((this.panelRect.width - width) / 2);
         this.hintRow.y = centerY;
      }

      // 12.3 for 12897484 bytes.
      private static function formatMegabytes(bytes:Number) : String
      {
         return (bytes / 1048576).toFixed(1);
      }
   }
}

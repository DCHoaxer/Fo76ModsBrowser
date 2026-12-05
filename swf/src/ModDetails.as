package
{
   import Styles.ModText;
   import Styles.WitcherOrnament;
   import Styles.WitcherTheme;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.geom.Rectangle;
   import flash.text.TextField;

   // The mod page, laid out like the Witcher 3 mod page: two framed panels side by side.
   // Left: the name, the large picture, a strip of up to 5 gallery pictures, the property rows
   // (author, last update, version) and the tag plates.
   // Right: the description (heading, paragraph and list blocks) that scrolls, a band with file size,
   // downloads, endorsements and the date added, and the hint plates. With a logged-in account the plates
   // also hold the endorse and track actions, and a line above them shows an action error or, when no
   // account is logged in, a note about the API key. An Install plate (Update, Reinstall/Uninstall) opens
   // the install overlay, which the window draws over this page (InstallPanel).
   // Sizes in the 736 x 848 design of one Witcher 3 panel are multiplied by the scale d.
   //
   // The page opens with what the list already knows (setMod) and shows "Loading..." in the
   // description until the plugin's setDetails arrives (setDetails). The pictures are not stored here:
   // imageLookup(modId, index) returns them at drawing time (index -1 is the list thumbnail, shown as
   // the large picture until picture 0 arrives).
   public class ModDetails extends Sprite
   {

      private static const DESIGN_PANEL_WIDTH:Number = 736;

      private static const DESIGN_PANEL_HEIGHT:Number = 848;

      private static const GALLERY_CELLS:int = 5;

      // The picture count the plugin may announce; ThumbnailStore keeps the same limit.
      private static const MAX_IMAGES:int = ThumbnailStore.MAX_DETAIL_IMAGES;

      // Paragraphs are justified when the game's text field supports it; otherwise they stay left aligned.
      private static const PARAGRAPH_ALIGN:String = "justify";

      // Text keys of the four property rows (author, last update, version, tags) and of the four labels of
      // the stats band (file size, downloads, endorsements, date added).
      private static const ROW_LABEL_KEYS:Array = ["details_author","details_last_updated","details_version","details_tags"];

      private static const STAT_LABEL_KEYS:Array = ["details_file_size","details_downloads","details_endorsements","details_added"];

      // Longest action error shown; a longer Nexus message is cut.
      private static const MAX_NOTICE_LENGTH:int = 140;

      public static const HINT_ENDORSE:String = "endorse";

      public static const HINT_TRACK:String = "track";

      public static const HINT_INSTALL:String = "install";

      // Returns the picture for (modId:int, index:int) or null. Set by the window.
      public var imageLookup:Function = null;

      private var panels:Shape = new Shape();

      // Frames around the large picture and the gallery entries; the pictures are the ImageViews below.
      private var imageShape:Shape = new Shape();

      private var mainView:ImageView = new ImageView(WitcherTheme.IMAGE_BACKGROUND);

      // One view per visible gallery cell, GALLERY_CELLS in all; the unused ones are hidden.
      private var stripViews:Array = [];

      private var stripShape:Shape = new Shape();

      private var galleryFrame:Shape = new Shape();

      private var rowShape:Shape = new Shape();

      private var tagLayer:Sprite = new Sprite();

      private var tagShape:Shape = new Shape();

      private var tagMoreShape:Shape = new Shape();

      private var descriptionLayer:Sprite = new Sprite();

      private var bulletShape:Shape = new Shape();

      private var scrollShape:Shape = new Shape();

      private var statsShape:Shape = new Shape();

      private var hintRow:HintRow = new HintRow();

      private var titleField:TextField = null;

      private var rowLabelFields:Array = [];

      private var rowValueFields:Array = [];

      private var tagFields:Array = [];

      private var messageField:TextField = null;

      private var noticeField:TextField = null;

      private var statLabelFields:Array = [];

      private var statValueFields:Array = [];

      private var modIdValue:int = 0;

      private var nameText:String = "";

      private var author:String = "";

      private var version:String = "";

      private var updatedAt:String = "";

      private var createdAt:String = "";

      // File size in KB; -1 when the page JSON had none.
      private var fileSize:Number = -1;

      private var downloads:Number = 0;

      private var endorsements:Number = 0;

      private var summary:String = "";

      private var tags:Array = [];

      private var blocks:Array = [];

      private var imageCount:int = 0;

      private var errorText:String = "";

      private var loaded:Boolean = false;

      private var selectedImage:int = 0;

      private var galleryFirst:int = 0;

      private var scrollY:Number = 0;

      private var contentHeight:Number = 0;

      private var gamepadMode:Boolean = false;

      // Account and viewer state of the shown mod, set by setViewer. pendingAction is "" or the action
      // (endorse, abstain, track, untrack) that is running for this mod.
      private var accountKnown:Boolean = false;

      private var loggedIn:Boolean = false;

      private var endorsedByUser:Boolean = false;

      private var trackedByUser:Boolean = false;

      private var pendingAction:String = "";

      private var actionError:String = "";

      // Text key of a notice with fixed text; "" when the notice is actionError.
      private var noticeKey:String = "";

      // True when the plugin cannot give details and the list gave no summary either.
      private var noDetails:Boolean = false;

      // Colour of the notice line text: ERROR for an action error, TEXT_NORMAL for a plain note.
      private var noticeColor:uint = WitcherTheme.ERROR;

      // Text key of the label of the Install plate: hint_install, hint_update or hint_reinstall_uninstall.
      private var installLabel:String = "hint_install";

      // Geometry in the coordinates of this object, set by layout.
      private var detailWidth:Number = 0;

      private var detailHeight:Number = 0;

      private var d:Number = 1;

      private var panelWidth:Number = 0;

      private var panelHeight:Number = 0;

      private var rightX:Number = 0;

      private var imageRect:Rectangle = new Rectangle();

      private var stripRects:Array = [];

      private var stripIndexes:Array = [];

      private var descriptionRect:Rectangle = new Rectangle();

      private var statsTop:Number = 0;

      public function ModDetails()
      {
         super();
         this.mouseEnabled = false;
         this.mouseChildren = false;
         this.visible = false;
         this.addChild(this.panels);
         this.addChild(this.mainView);
         for(var cellIndex:int = 0; cellIndex < GALLERY_CELLS; cellIndex++)
         {
            var cellView:ImageView = new ImageView(WitcherTheme.IMAGE_BACKGROUND);
            cellView.visible = false;
            this.stripViews.push(cellView);
            this.addChild(cellView);
         }
         this.addChild(this.imageShape);
         this.addChild(this.stripShape);
         this.addChild(this.galleryFrame);
         this.addChild(this.rowShape);
         this.titleField = ModText.createField(this,"details_title"," ",WitcherTheme.PAGE_TITLE);
         var i:int;
         for(i = 0; i < ROW_LABEL_KEYS.length; i++)
         {
            this.rowLabelFields.push(ModText.createField(this,"details_row_label_" + i,Texts.get(String(ROW_LABEL_KEYS[i])),WitcherTheme.ROW_LABEL));
         }
         for(i = 0; i < 3; i++)
         {
            this.rowValueFields.push(ModText.createField(this,"details_row_value_" + i," ",WitcherTheme.ROW_VALUE,"right"));
         }
         this.tagLayer.mouseEnabled = false;
         this.tagLayer.mouseChildren = false;
         this.tagLayer.addChild(this.tagShape);
         this.addChild(this.tagLayer);
         this.addChild(this.tagMoreShape);
         this.descriptionLayer.mouseEnabled = false;
         this.descriptionLayer.mouseChildren = false;
         this.descriptionLayer.addChild(this.bulletShape);
         this.addChild(this.descriptionLayer);
         this.messageField = ModText.createField(this,"details_message"," ",WitcherTheme.DESCRIPTION_TEXT,"left",true);
         this.noticeField = ModText.createField(this,"details_notice"," ",WitcherTheme.ERROR,"center",true);
         this.noticeField.visible = false;
         this.addChild(this.scrollShape);
         this.addChild(this.statsShape);
         for(i = 0; i < STAT_LABEL_KEYS.length; i++)
         {
            this.statLabelFields.push(ModText.createField(this,"details_stat_label_" + i,Texts.get(String(STAT_LABEL_KEYS[i])),WitcherTheme.STATS_LABEL));
            this.statValueFields.push(ModText.createField(this,"details_stat_value_" + i," ",WitcherTheme.STATS_VALUE));
         }
         this.addChild(this.hintRow);
      }

      public function get modId() : int
      {
         return this.modIdValue;
      }

      // True when the plugin announced more than one picture, so the strip and its keys exist.
      public function get hasGallery() : Boolean
      {
         return this.imageCount > 1;
      }

      // The version of the mod, sent with endorse and abstain requests.
      public function get versionText() : String
      {
         return this.version;
      }

      public function get modName() : String
      {
         return this.nameText;
      }

      // The scale of the layout (Witcher 3 panel pixels to window pixels), used by the install overlay.
      public function get layoutScale() : Number
      {
         return this.d;
      }

      public function get imagesAnnounced() : int
      {
         return this.imageCount;
      }

      public function get detailsLoaded() : Boolean
      {
         return this.loaded;
      }

      // width and height are the size of the area the two panels fill.
      public function layout(width:Number, height:Number) : void
      {
         this.detailWidth = width;
         this.detailHeight = height;
         var gap:Number = Math.max(8,Math.round(width * 0.0139));
         this.panelWidth = Math.floor((width - gap) / 2);
         this.panelHeight = height;
         this.rightX = this.panelWidth + gap;
         this.d = Math.min(this.panelWidth / DESIGN_PANEL_WIDTH,this.panelHeight / DESIGN_PANEL_HEIGHT);
         this.rebuild();
      }

      // Starts a page with what the list page knows about the mod.
      public function setMod(item:Object) : void
      {
         this.modIdValue = int(Number(item.modId) || 0);
         this.nameText = item.name != null ? String(item.name) : "";
         this.author = item.author != null ? String(item.author) : "";
         this.version = item.version != null ? String(item.version) : "";
         this.updatedAt = item.updatedAt != null ? String(item.updatedAt) : "";
         this.createdAt = item.createdAt != null ? String(item.createdAt) : "";
         this.fileSize = item.fileSize != null ? Number(item.fileSize) : -1;
         this.downloads = Number(item.downloads) || 0;
         this.endorsements = Number(item.endorsements) || 0;
         this.summary = item.summary != null ? String(item.summary) : "";
         this.tags = [];
         this.blocks = [];
         this.imageCount = 0;
         this.errorText = "";
         this.noDetails = false;
         this.actionError = "";
         this.noticeKey = "";
         this.noticeColor = WitcherTheme.ERROR;
         this.loaded = false;
         this.selectedImage = 0;
         this.galleryFirst = 0;
         this.scrollY = 0;
         this.rebuild();
      }

      // Account and viewer state for the shown mod. known is false until the plugin sent setAccount.
      // pending is "" or the action running for this mod. Redraws the endorsements value and the plates.
      public function setViewer(known:Boolean, loggedIn:Boolean, endorsed:Boolean, tracked:Boolean, pending:String) : void
      {
         this.accountKnown = known;
         this.loggedIn = loggedIn;
         this.endorsedByUser = endorsed;
         this.trackedByUser = tracked;
         this.pendingAction = pending;
         if(this.detailWidth == 0)
         {
            return;
         }
         this.layoutStats();
         this.drawHints();
      }

      // The error of a failed endorse or track request, shown above the plates. "" removes it.
      public function setActionError(text:String) : void
      {
         this.setNotice(text,WitcherTheme.ERROR);
      }

      // A line above the plates in the given colour. "" removes it.
      public function setNotice(text:String, color:uint) : void
      {
         this.actionError = text.length > MAX_NOTICE_LENGTH ? text.substr(0,MAX_NOTICE_LENGTH) + "..." : text;
         this.noticeKey = "";
         this.noticeColor = color;
         this.drawHints();
      }

      // Like setNotice, with the text of a Texts key. The line changes language with setTexts.
      public function setNoticeKey(key:String, color:uint) : void
      {
         this.actionError = "";
         this.noticeKey = key;
         this.noticeColor = color;
         this.drawHints();
      }

      // Draws the page again after the texts changed.
      public function refreshTexts() : void
      {
         this.rebuild();
      }

      // The label of the Install plate, as a text key.
      public function setInstallLabel(label:String) : void
      {
         if(label == this.installLabel)
         {
            return;
         }
         this.installLabel = label;
         this.drawHints();
      }

      // The id of the action plate under a point given in the coordinates of this object, or "".
      public function hintActionAt(localX:Number, localY:Number) : String
      {
         return this.hintRow.idAt(localX - this.hintRow.x,localY - this.hintRow.y);
      }

      // The plugin's answer. Empty or missing fields keep what the list page gave.
      public function setDetails(info:Object) : void
      {
         if(info.name != null && String(info.name) != "")
         {
            this.nameText = String(info.name);
         }
         if(info.author != null && String(info.author) != "")
         {
            this.author = String(info.author);
         }
         if(info.version != null && String(info.version) != "")
         {
            this.version = String(info.version);
         }
         if(info.updatedAt != null && String(info.updatedAt) != "")
         {
            this.updatedAt = String(info.updatedAt);
         }
         if(info.createdAt != null && String(info.createdAt) != "")
         {
            this.createdAt = String(info.createdAt);
         }
         if(info.fileSize != null)
         {
            this.fileSize = Number(info.fileSize) || 0;
         }
         if(info.downloads != null)
         {
            this.downloads = Number(info.downloads) || 0;
         }
         if(info.endorsements != null)
         {
            this.endorsements = Number(info.endorsements) || 0;
         }
         this.tags = [];
         for each(var tag:* in info.tags as Array)
         {
            this.tags.push(String(tag));
         }
         this.blocks = info.blocks is Array ? info.blocks as Array : [];
         this.imageCount = Math.max(0,Math.min(MAX_IMAGES,int(Number(info.imageCount) || 0)));
         if(this.selectedImage >= this.imageCount)
         {
            this.selectedImage = 0;
            this.galleryFirst = 0;
         }
         this.galleryFirst = Math.max(0,Math.min(this.galleryFirst,this.imageCount - GALLERY_CELLS));
         this.errorText = info.error != null ? String(info.error) : "";
         this.noDetails = false;
         this.loaded = true;
         this.scrollY = 0;
         this.rebuild();
      }

      // For a plugin without requestDetails: the page shows the summary of the list as the description.
      public function setUnavailable() : void
      {
         this.loaded = true;
         this.blocks = this.summary != "" ? [{"type":"paragraph","text":this.summary}] : [];
         this.errorText = "";
         this.noDetails = this.summary == "";
         this.rebuild();
      }

      // Releases the pictures so the store can dispose them.
      public function clearImages() : void
      {
         this.mainView.clearImage();
         for each(var cellView:ImageView in this.stripViews)
         {
            cellView.clearImage();
         }
         this.imageShape.graphics.clear();
         this.stripShape.graphics.clear();
         this.galleryFrame.graphics.clear();
      }

      public function setGamepadMode(value:Boolean) : void
      {
         if(value == this.gamepadMode)
         {
            return;
         }
         this.gamepadMode = value;
         this.hintRow.padGlyphs = value;
         this.drawHints();
      }

      public function setPulseAlpha(value:Number) : void
      {
         this.galleryFrame.alpha = value;
      }

      // Redraws the large picture and the strip, after a picture was stored.
      public function redrawImages() : void
      {
         this.drawImages();
      }

      // Selects the next (step 1) or previous (step -1) gallery picture.
      public function moveGallery(step:int) : void
      {
         if(this.imageCount > 1)
         {
            this.selectImage(this.selectedImage + step);
         }
      }

      public function selectImage(index:int) : void
      {
         var clamped:int = Math.max(0,Math.min(this.imageCount - 1,index));
         if(clamped == this.selectedImage)
         {
            return;
         }
         this.selectedImage = clamped;
         if(clamped < this.galleryFirst)
         {
            this.galleryFirst = clamped;
         }
         else if(clamped >= this.galleryFirst + GALLERY_CELLS)
         {
            this.galleryFirst = clamped - GALLERY_CELLS + 1;
         }
         this.updateStripIndexes();
         this.drawImages();
      }

      // The strip cell i shows picture galleryFirst + i. layoutLeftPanel makes the cells; this keeps the
      // indexes of the cells in step with galleryFirst when the selection scrolls the strip.
      private function updateStripIndexes() : void
      {
         for(var cell:int = 0; cell < this.stripIndexes.length; cell++)
         {
            this.stripIndexes[cell] = this.galleryFirst + cell;
         }
      }

      // Index of the gallery picture under a point given in the coordinates of this object, or -1.
      public function galleryIndexAt(localX:Number, localY:Number) : int
      {
         for(var i:int = 0; i < this.stripRects.length; i++)
         {
            if((this.stripRects[i] as Rectangle).contains(localX,localY))
            {
               return int(this.stripIndexes[i]);
            }
         }
         return -1;
      }

      // Scrolls the description by a number of pixels at the layout scale; negative scrolls up.
      public function scrollDescription(pixels:Number) : void
      {
         this.setScroll(this.scrollY + pixels);
      }

      // Scrolls by almost one visible page; direction is -1 or 1.
      public function scrollDescriptionPage(direction:int) : void
      {
         this.setScroll(this.scrollY + direction * (this.descriptionRect.height - 40 * this.d));
      }

      // The unit of one key press or wheel step, in pixels.
      public function get scrollStep() : Number
      {
         return Math.round(40 * this.d);
      }

      // Lines of the status shown for diagnostics().
      public function describe() : String
      {
         return "open:" + this.modIdValue + " loaded:" + (this.loaded ? "yes" : "no") + " images:" + this.imageCount + " selected:" + this.selectedImage + " blocks:" + this.blocks.length;
      }

      private function setScroll(value:Number) : void
      {
         var limit:Number = Math.max(0,this.contentHeight - this.descriptionRect.height);
         this.scrollY = Math.max(0,Math.min(limit,Math.round(value)));
         this.applyScroll();
      }

      private function applyScroll() : void
      {
         if(this.descriptionRect.width > 0)
         {
            this.descriptionLayer.scrollRect = new Rectangle(0,this.scrollY,this.descriptionRect.width,this.descriptionRect.height);
         }
         this.drawScrollbar();
      }

      private function rebuild() : void
      {
         if(this.detailWidth == 0)
         {
            return;
         }
         this.drawPanels();
         this.layoutLeftPanel();
         this.drawImages();
         this.layoutTags();
         this.layoutDescription();
         this.layoutStats();
         this.drawHints();
      }

      private function drawPanels() : void
      {
         var g:* = this.panels.graphics;
         g.clear();
         var notch:Number = Math.max(3,Math.round(6 * this.d));
         WitcherOrnament.framedPanel(g,0,0,this.panelWidth,this.panelHeight,notch,WitcherTheme.PAGE_CENTER,WitcherTheme.PAGE_EDGE,WitcherTheme.PAGE_BORDER);
         WitcherOrnament.framedPanel(g,this.rightX,0,this.panelWidth,this.panelHeight,notch,WitcherTheme.PAGE_CENTER,WitcherTheme.PAGE_EDGE,WitcherTheme.PAGE_BORDER);
      }

      // Title, image and strip rectangles, the property rows and their dividers.
      private function layoutLeftPanel() : void
      {
         var d:Number = this.d;
         var side:Number = Math.round(7 * d);
         var titleSize:Number = Math.max(12,Math.round(24 * d));
         ModText.setSize(this.titleField,titleSize,WitcherTheme.PAGE_TITLE);
         ModText.place(this.titleField,Math.round(19 * d) - 2,Math.round(27 * d) - ModText.lineHeight(titleSize) / 2,this.panelWidth - Math.round(38 * d) + 4,ModText.lineHeight(titleSize));
         ModText.setFittedText(this.titleField,this.nameText.toUpperCase(),WitcherTheme.PAGE_TITLE);
         var rowsTop:Number = this.panelHeight - Math.round(258 * d);
         var imageTop:Number = Math.round(52 * d);
         var imageWidth:Number = this.panelWidth - side * 2;
         var bottomLimit:Number = rowsTop - Math.round(13 * d);
         var cellHeight:Number = 0;
         this.stripRects = [];
         this.stripIndexes = [];
         if(this.hasGallery)
         {
            var gapX:Number = Math.max(2,Math.round(3 * d));
            var cellWidth:Number = Math.floor((imageWidth - (GALLERY_CELLS - 1) * gapX) / GALLERY_CELLS);
            cellHeight = Math.round(cellWidth * 9 / 16);
            var stripTop:Number = rowsTop - Math.round(33 * d) - cellHeight;
            bottomLimit = stripTop - Math.round(13 * d);
            var visibleCells:int = Math.min(GALLERY_CELLS,this.imageCount);
            for(var cell:int = 0; cell < visibleCells; cell++)
            {
               this.stripRects.push(new Rectangle(side + cell * (cellWidth + gapX),stripTop,cellWidth,cellHeight));
               this.stripIndexes.push(this.galleryFirst + cell);
            }
         }
         var imageHeight:Number = Math.min(Math.round(imageWidth * 9 / 16),bottomLimit - imageTop);
         this.imageRect = new Rectangle(side,imageTop,imageWidth,imageHeight);
         var g:* = this.rowShape.graphics;
         g.clear();
         var rowSize:Number = Math.max(11,Math.round(22 * d));
         var rowLineH:Number = ModText.lineHeight(rowSize);
         var textLeft:Number = Math.round(19 * d);
         var valueLeft:Number = Math.round(this.panelWidth * 0.36);
         var values:Array = [this.author,ModText.formatDate(this.updatedAt),this.version];
         for(var i:int = 0; i < 4; i++)
         {
            var rowTop:Number = rowsTop + i * Math.round(50 * d);
            var centerY:Number = rowTop + Math.round(25 * d);
            var label:TextField = this.rowLabelFields[i] as TextField;
            ModText.setSize(label,rowSize,WitcherTheme.ROW_LABEL);
            ModText.place(label,textLeft - 2,centerY - rowLineH / 2,valueLeft - textLeft,rowLineH);
            ModText.setText(label,Texts.get(String(ROW_LABEL_KEYS[i])),WitcherTheme.ROW_LABEL);
            if(i < 3)
            {
               var value:TextField = this.rowValueFields[i] as TextField;
               ModText.setSize(value,rowSize,WitcherTheme.ROW_VALUE);
               ModText.place(value,valueLeft,centerY - rowLineH / 2,this.panelWidth - textLeft - valueLeft + 2,rowLineH);
               ModText.setFittedText(value,String(values[i]) != "" ? String(values[i]) : "-",WitcherTheme.ROW_VALUE);
               g.beginFill(WitcherTheme.ROW_LINE,1);
               g.drawRect(textLeft,rowTop + Math.round(50 * d) - 3,this.panelWidth - textLeft * 2,2);
               g.endFill();
            }
         }
      }

      private function drawImages() : void
      {
         if(this.detailWidth == 0)
         {
            return;
         }
         var g:* = this.imageShape.graphics;
         g.clear();
         this.mainView.x = this.imageRect.x;
         this.mainView.y = this.imageRect.y;
         this.mainView.setArea(this.imageRect.width,this.imageRect.height);
         this.mainView.setImage(this.findPicture(this.selectedImage));
         WitcherOrnament.outline(g,this.imageRect.x - 1,this.imageRect.y - 1,this.imageRect.width + 2,this.imageRect.height + 2,WitcherTheme.PAGE_BORDER,1);
         var s:* = this.stripShape.graphics;
         s.clear();
         var f:* = this.galleryFrame.graphics;
         f.clear();
         for(var i:int = 0; i < this.stripViews.length; i++)
         {
            var cellView:ImageView = this.stripViews[i] as ImageView;
            if(i >= this.stripRects.length)
            {
               cellView.visible = false;
               cellView.clearImage();
               continue;
            }
            var rect:Rectangle = this.stripRects[i] as Rectangle;
            var index:int = int(this.stripIndexes[i]);
            cellView.visible = true;
            cellView.x = rect.x;
            cellView.y = rect.y;
            cellView.setArea(rect.width,rect.height);
            cellView.setImage(this.findPicture(index));
            WitcherOrnament.outline(s,rect.x,rect.y,rect.width,rect.height,WitcherTheme.PAGE_BORDER,1);
            if(index == this.selectedImage)
            {
               WitcherOrnament.selectionFrame(f,rect.x - 2,rect.y - 2,rect.width + 4,rect.height + 4,WitcherTheme.SELECTION,3,3);
            }
         }
      }

      // The stored picture index of the mod, or null; picture 0 falls back to the list thumbnail.
      private function findPicture(index:int) : Object
      {
         if(this.imageLookup == null)
         {
            return null;
         }
         var image:Object = this.imageLookup(this.modIdValue,index) as Object;
         if(image == null && index == 0)
         {
            image = this.imageLookup(this.modIdValue,-1) as Object;
         }
         return image;
      }

      // Tag plates to the right of the "Tags:" label. They are clipped at the panel edge; a small arrow
      // marks that more tags follow.
      private function layoutTags() : void
      {
         var d:Number = this.d;
         var rowsTop:Number = this.panelHeight - Math.round(258 * d);
         var centerY:Number = rowsTop + 3 * Math.round(50 * d) + Math.round(25 * d);
         var plateHeight:Number = Math.round(40 * d);
         var left:Number = Math.round(247 * d);
         var areaWidth:Number = this.panelWidth - Math.round(43 * d) - left;
         this.tagLayer.x = left;
         this.tagLayer.y = centerY - plateHeight / 2;
         this.tagLayer.scrollRect = new Rectangle(0,0,areaWidth,plateHeight);
         var textSize:Number = Math.max(10,Math.round(20 * d));
         var lineH:Number = ModText.lineHeight(textSize);
         var padding:Number = Math.round(9 * d);
         var gap:Number = Math.round(6 * d);
         while(this.tagFields.length < this.tags.length)
         {
            this.tagFields.push(ModText.createField(this.tagLayer,"details_tag_" + this.tagFields.length," ",WitcherTheme.TAG_TEXT));
         }
         var g:* = this.tagShape.graphics;
         g.clear();
         var x:Number = 0;
         for(var i:int = 0; i < this.tagFields.length; i++)
         {
            var field:TextField = this.tagFields[i] as TextField;
            field.visible = i < this.tags.length;
            if(i >= this.tags.length)
            {
               continue;
            }
            ModText.setSize(field,textSize,WitcherTheme.TAG_TEXT);
            ModText.setText(field,String(this.tags[i]),WitcherTheme.TAG_TEXT);
            var textWidth:Number = Math.ceil(field.textWidth);
            var plateWidth:Number = textWidth + padding * 2;
            g.beginFill(WitcherTheme.TAG_FILL,1);
            g.drawRect(x,0,plateWidth,plateHeight);
            g.endFill();
            WitcherOrnament.outline(g,x,0,plateWidth,plateHeight,WitcherTheme.TAG_BORDER,1);
            ModText.place(field,x + padding - 2,(plateHeight - lineH) / 2,textWidth + 6,lineH);
            x += plateWidth + gap;
         }
         var more:* = this.tagMoreShape.graphics;
         more.clear();
         if(x - gap > areaWidth)
         {
            WitcherOrnament.sideArrow(more,this.panelWidth - Math.round(26 * d),centerY,Math.round(16 * d),1,WitcherTheme.TAG_MORE);
         }
      }

      // The description area, or the loading or error text in its place.
      private function layoutDescription() : void
      {
         var d:Number = this.d;
         var left:Number = this.rightX + Math.round(23 * d);
         var top:Number = Math.round(14 * d);
         this.statsTop = this.panelHeight - Math.round(228 * d);
         this.descriptionRect = new Rectangle(left,top,Math.round(665 * d),this.statsTop - top - Math.round(14 * d));
         this.descriptionLayer.x = left;
         this.descriptionLayer.y = top;
         while(this.descriptionLayer.numChildren > 1)
         {
            this.descriptionLayer.removeChildAt(1);
         }
         this.bulletShape.graphics.clear();
         var messageSize:Number = Math.max(11,Math.round(20 * d));
         var message:String = "";
         if(this.errorText != "")
         {
            message = this.errorText;
         }
         else if(this.noDetails)
         {
            message = Texts.get("details_unavailable");
         }
         else if(!this.loaded)
         {
            message = Texts.get("status_loading");
         }
         this.messageField.visible = message != "";
         if(message != "")
         {
            var messageColor:uint = this.errorText != "" || this.noDetails ? WitcherTheme.ERROR : WitcherTheme.DESCRIPTION_TEXT;
            ModText.setSize(this.messageField,messageSize,messageColor);
            ModText.place(this.messageField,left - 2,top,this.descriptionRect.width + 4,ModText.lineHeight(messageSize) * 3);
            ModText.setText(this.messageField,message,messageColor);
            this.contentHeight = 0;
            this.setScroll(0);
            return;
         }
         this.contentHeight = this.buildBlocks();
         this.setScroll(this.scrollY);
      }

      // Creates one field per block (one per item for a list) in descriptionLayer. Returns the content height.
      private function buildBlocks() : Number
      {
         var d:Number = this.d;
         var width:Number = this.descriptionRect.width;
         var y:Number = 0;
         var g:* = this.bulletShape.graphics;
         var paragraphSize:Number = Math.max(10,Math.round(20 * d));
         var headingSize:Number = Math.max(11,Math.round(22 * d));
         for(var i:int = 0; i < this.blocks.length; i++)
         {
            var block:Object = this.blocks[i] as Object;
            if(block == null)
            {
               continue;
            }
            var type:String = String(block.type);
            if(type == "heading")
            {
               if(y > 0)
               {
                  y += Math.round(18 * d);
               }
               y = this.addBlockField(this.blockText(block).toUpperCase(),headingSize,"left",0,y,width) + Math.round(4 * d);
            }
            else if(type == "list")
            {
               var indent:Number = Math.round(20 * d);
               for each(var item:* in block.items as Array)
               {
                  var itemTop:Number = y;
                  y = this.addBlockField(String(item),paragraphSize,"left",indent,y,width - indent) + Math.round(4 * d);
                  g.beginFill(WitcherTheme.DESCRIPTION_TEXT,1);
                  g.drawCircle(Math.round(7 * d),itemTop + ModText.lineHeight(paragraphSize) / 2,Math.max(2,Math.round(2.5 * d)));
                  g.endFill();
               }
            }
            else
            {
               y = this.addBlockField(this.blockText(block),paragraphSize,PARAGRAPH_ALIGN,0,y,width);
            }
            y += Math.round(10 * d);
         }
         return Math.max(0,y - Math.round(10 * d));
      }

      private function blockText(block:Object) : String
      {
         return block.text != null ? String(block.text) : "";
      }

      // Adds a wrapped text field at (x, y) in descriptionLayer and returns the y under it.
      private function addBlockField(text:String, size:Number, align:String, x:Number, y:Number, width:Number) : Number
      {
         var field:TextField = ModText.createField(this.descriptionLayer,"details_block",text,WitcherTheme.DESCRIPTION_TEXT,align,true);
         ModText.setSize(field,size,WitcherTheme.DESCRIPTION_TEXT);
         ModText.place(field,x - 2,y,width + 4,ModText.lineHeight(size));
         ModText.setText(field,text,WitcherTheme.DESCRIPTION_TEXT);
         field.height = Math.ceil(field.textHeight) + 4;
         return y + field.height - 2;
      }

      private function drawScrollbar() : void
      {
         var g:* = this.scrollShape.graphics;
         g.clear();
         var limit:Number = this.contentHeight - this.descriptionRect.height;
         if(limit <= 0 || this.descriptionRect.height <= 0)
         {
            return;
         }
         var width:Number = Math.max(10,Math.round(22 * this.d));
         var x:Number = this.rightX + this.panelWidth - Math.round(41 * this.d);
         var trackTop:Number = this.descriptionRect.y;
         var trackHeight:Number = this.descriptionRect.height;
         g.beginFill(WitcherTheme.SCROLL_TRACK,0.7);
         g.drawRect(x + width / 2 - 1,trackTop,2,trackHeight);
         g.endFill();
         var thumbHeight:Number = Math.max(Math.round(48 * this.d),trackHeight * this.descriptionRect.height / this.contentHeight);
         var thumbTop:Number = trackTop + (trackHeight - thumbHeight) * this.scrollY / limit;
         WitcherOrnament.roundedThumb(g,x,thumbTop,width,thumbHeight,WitcherTheme.SCROLL_THUMB,WitcherTheme.SCROLL_THUMB_BORDER);
      }

      // Tan line, dark header band with four labels, and the icon and value under each label.
      private function layoutStats() : void
      {
         var d:Number = this.d;
         var left:Number = this.rightX + Math.round(24 * d);
         var bandWidth:Number = this.panelWidth - Math.round(48 * d);
         var columnWidth:Number = bandWidth / 4;
         var headerHeight:Number = Math.round(30 * d);
         var g:* = this.statsShape.graphics;
         g.clear();
         g.beginFill(WitcherTheme.STATS_LINE,1);
         g.drawRect(left,this.statsTop,bandWidth,2);
         g.endFill();
         g.beginFill(WitcherTheme.STATS_HEADER,1);
         g.drawRect(left,this.statsTop + 2,bandWidth,headerHeight);
         g.endFill();
         var labelSize:Number = Math.max(10,Math.round(16 * d));
         var valueSize:Number = Math.max(11,Math.round(20 * d));
         var labelLineH:Number = ModText.lineHeight(labelSize);
         var valueLineH:Number = ModText.lineHeight(valueSize);
         var valueCenterY:Number = this.statsTop + 2 + headerHeight + Math.round(20 * d);
         var iconSize:Number = Math.round(20 * d);
         var iconSlot:Number = Math.round(iconSize * 1.3);
         var endorsementText:String = this.endorsedByUser ? Texts.get("details_endorsed_by_you",ModText.formatCompact(this.endorsements)) : ModText.formatCompact(this.endorsements);
         var values:Array = [this.fileSize >= 0 ? ModText.formatFileSize(this.fileSize) : "-",ModText.formatCompact(this.downloads),endorsementText,this.createdAt != "" ? ModText.formatDate(this.createdAt) : "-"];
         for(var i:int = 0; i < 4; i++)
         {
            var columnX:Number = left + i * columnWidth;
            var label:TextField = this.statLabelFields[i] as TextField;
            ModText.setSize(label,labelSize,WitcherTheme.STATS_LABEL);
            ModText.setText(label,Texts.get(String(STAT_LABEL_KEYS[i])),WitcherTheme.STATS_LABEL);
            ModText.place(label,columnX + Math.round(2 * d) - 2,this.statsTop + 2 + (headerHeight - labelLineH) / 2,columnWidth,labelLineH);
            var iconX:Number = columnX + Math.round(4 * d) + iconSlot / 2;
            if(i == 0)
            {
               WitcherOrnament.databaseIcon(g,iconX,valueCenterY,iconSize,WitcherTheme.STATS_VALUE,WitcherTheme.PAGE_ICON_CUT);
            }
            else if(i == 1)
            {
               WitcherOrnament.downloadIcon(g,iconX,valueCenterY,iconSize,WitcherTheme.STATS_VALUE,WitcherTheme.PAGE_ICON_CUT);
            }
            else if(i == 2)
            {
               WitcherOrnament.thumbsUpIcon(g,iconX,valueCenterY,iconSize,this.endorsedByUser ? WitcherTheme.SELECTION : WitcherTheme.STATS_VALUE);
            }
            else
            {
               WitcherOrnament.calendarIcon(g,iconX,valueCenterY,iconSize,WitcherTheme.STATS_VALUE);
            }
            var value:TextField = this.statValueFields[i] as TextField;
            ModText.setSize(value,valueSize,WitcherTheme.STATS_VALUE);
            ModText.setText(value,String(values[i]),WitcherTheme.STATS_VALUE);
            ModText.place(value,columnX + Math.round(4 * d) + iconSlot + Math.round(6 * d) - 2,valueCenterY - valueLineH / 2,columnWidth - iconSlot - Math.round(10 * d),valueLineH);
         }
      }

      // [Esc] Back, [Left/Right] Images when there is a gallery, and with a logged-in account the endorse
      // and track plates, centered at the bottom of the right panel. A plate shows "Endorsing..." or
      // "Tracking..." while its request runs. The notice line goes above the plates.
      private function drawHints() : void
      {
         if(this.detailWidth == 0)
         {
            return;
         }
         var entries:Array = this.gamepadMode ? [["B",Texts.get("hint_back")]] : [["Esc",Texts.get("hint_back")]];
         if(this.hasGallery)
         {
            entries.push(this.gamepadMode ? ["LB/RB",Texts.get("hint_images")] : [Texts.get("hint_key_left_right"),Texts.get("hint_images")]);
         }
         entries.push([this.gamepadMode ? "A" : "I",Texts.get(this.installLabel),HINT_INSTALL]);
         if(this.loggedIn)
         {
            entries.push([this.gamepadMode ? "Y" : "V",this.endorseLabel(),HINT_ENDORSE]);
            entries.push([this.gamepadMode ? "X" : "T",this.trackLabel(),HINT_TRACK]);
         }
         var size:Number = Math.max(10,Math.round(17 * this.d));
         var width:Number = this.hintRow.setHints(entries,size);
         var available:Number = this.panelWidth - Math.round(16 * this.d);
         if(width > available)
         {
            // The plates are wider than the right panel (long labels); shrink the text to fit.
            size = Math.max(9,Math.floor(size * available / width));
            width = this.hintRow.setHints(entries,size);
         }
         this.hintRow.x = this.rightX + Math.max(Math.round(8 * this.d),Math.round((this.panelWidth - width) / 2));
         this.hintRow.y = this.panelHeight - Math.round(53 * this.d);
         this.drawNotice(size);
      }

      private function endorseLabel() : String
      {
         if(this.pendingAction == "endorse")
         {
            return Texts.get("details_endorsing");
         }
         if(this.pendingAction == "abstain")
         {
            return Texts.get("details_removing_endorsement");
         }
         return Texts.get(this.endorsedByUser ? "details_remove_endorsement" : "details_endorse");
      }

      private function trackLabel() : String
      {
         if(this.pendingAction == "track")
         {
            return Texts.get("details_tracking");
         }
         if(this.pendingAction == "untrack")
         {
            return Texts.get("details_untracking");
         }
         return Texts.get(this.trackedByUser ? "details_untrack" : "details_track");
      }

      // One line above the plates: the action error in the error colour, or the API key note in muted
      // text while the plugin reported no logged-in account.
      private function drawNotice(size:Number) : void
      {
         var message:String = this.noticeKey != "" ? Texts.get(this.noticeKey) : this.actionError;
         var color:uint = this.noticeColor;
         if(message == "" && this.accountKnown && !this.loggedIn)
         {
            message = Texts.get("details_no_account");
            color = WitcherTheme.TEXT_NORMAL;
         }
         this.noticeField.visible = message != "";
         if(message == "")
         {
            return;
         }
         var left:Number = this.rightX + Math.round(24 * this.d);
         var lineH:Number = ModText.lineHeight(size);
         var bottom:Number = this.hintRow.y - Math.round(size * 0.9) - Math.round(6 * this.d);
         ModText.setSize(this.noticeField,size,color);
         ModText.place(this.noticeField,left - 2,bottom - lineH,this.panelWidth - Math.round(48 * this.d) + 4,lineH);
         ModText.setText(this.noticeField,message,color);
         this.noticeField.height = Math.ceil(this.noticeField.textHeight) + 4;
         this.noticeField.y = bottom - this.noticeField.height;
      }
   }
}

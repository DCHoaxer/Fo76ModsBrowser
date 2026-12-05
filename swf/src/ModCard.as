package
{
   import Styles.ModText;
   import Styles.WitcherOrnament;
   import Styles.WitcherTheme;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.text.TextField;

   // One mod card of the grid, 299 x 245 in the Witcher 3 list: the thumbnail fills the full card width
   // at the top (168 high), under it the name on one line, and a row with three icon and value pairs
   // (downloads, file size, endorsements). A 1 px border runs around the whole card. A tracked mod has a
   // check mark in a dark box at the top right of the thumbnail; an endorsed mod has its thumbs-up icon
   // and count in the selection colour. An installed mod has a small label on a dark plate at the bottom
   // left of the thumbnail (INSTALLED, UPDATE or REMOVED; Texts card_installed, card_update, card_removed). Sizes in that design are multiplied by the card scale. The window hit-tests by coordinates; the card has no
   // mouse handling.
   public class ModCard extends Sprite
   {

      public static const DESIGN_WIDTH:Number = 299;

      public static const DESIGN_HEIGHT:Number = 245;

      private static const THUMBNAIL_DESIGN_HEIGHT:Number = 168;

      private static const TEXT_DESIGN_SIZE:Number = 17;

      private var background:Shape = new Shape();

      private var thumbnail:ImageView = new ImageView(WitcherTheme.THUMBNAIL_PLACEHOLDER);

      private var border:Shape = new Shape();

      private var icons:Shape = new Shape();

      private var nameField:TextField = null;

      private var downloadsField:TextField = null;

      private var sizeField:TextField = null;

      private var endorsementsField:TextField = null;

      private var badgeField:TextField = null;

      private var cardWidth:Number = 0;

      private var cardHeight:Number = 0;

      private var cardScale:Number = 1;

      private var thumbnailHeight:Number = 0;

      private var mod:Object = null;

      private var endorsedByUser:Boolean = false;

      private var trackedByUser:Boolean = false;

      // Text key of the install label (card_installed, card_update or card_removed); "" for none.
      private var badgeText:String = "";

      public function ModCard()
      {
         super();
         this.mouseEnabled = false;
         this.mouseChildren = false;
         this.addChild(this.background);
         this.thumbnail.x = 1;
         this.thumbnail.y = 1;
         this.addChild(this.thumbnail);
         this.addChild(this.border);
         this.addChild(this.icons);
         this.nameField = ModText.createField(this,"card_name"," ",WitcherTheme.CARD_NAME);
         this.downloadsField = ModText.createField(this,"card_downloads"," ",WitcherTheme.CARD_NAME);
         this.sizeField = ModText.createField(this,"card_size"," ",WitcherTheme.CARD_NAME);
         this.endorsementsField = ModText.createField(this,"card_endorsements"," ",WitcherTheme.CARD_NAME);
         this.badgeField = ModText.createField(this,"card_badge"," ",WitcherTheme.SELECTION);
         this.badgeField.visible = false;
      }

      public function get modId() : int
      {
         return this.mod != null ? int(Number(this.mod.modId) || 0) : -1;
      }

      // width and height are the card size in pixels; the text sizes and inner positions follow from it.
      public function layout(width:Number, height:Number) : void
      {
         this.cardWidth = width;
         this.cardHeight = height;
         this.cardScale = width / DESIGN_WIDTH;
         this.thumbnailHeight = Math.round(height * THUMBNAIL_DESIGN_HEIGHT / DESIGN_HEIGHT);
         this.background.graphics.clear();
         this.background.graphics.beginFill(WitcherTheme.CARD_BODY,1);
         this.background.graphics.drawRect(0,0,width,height);
         this.background.graphics.endFill();
         this.border.graphics.clear();
         WitcherOrnament.outline(this.border.graphics,0,0,width,height,WitcherTheme.CARD_BORDER,1);
         var textSize:Number = Math.max(10,Math.round(TEXT_DESIGN_SIZE * this.cardScale));
         ModText.setSize(this.nameField,textSize,WitcherTheme.CARD_NAME);
         ModText.setSize(this.downloadsField,textSize,WitcherTheme.CARD_NAME);
         ModText.setSize(this.sizeField,textSize,WitcherTheme.CARD_NAME);
         ModText.setSize(this.endorsementsField,textSize,WitcherTheme.CARD_NAME);
         this.refresh(this.thumbnail.currentImage);
      }

      // Shows the mod, or hides the card when mod is null. image is the stored thumbnail (LoadedImage, BitmapData or ThumbnailMosaic) or null; badge is the text key of the install label. The picture is not reloaded when it is the one already shown.
      public function setMod(item:Object, image:Object, badge:String = "") : void
      {
         this.mod = item;
         this.badgeText = badge;
         this.visible = item != null;
         if(item == null)
         {
            this.thumbnail.clearImage();
            return;
         }
         this.refresh(image);
      }

      // Sets the tracked mark and the endorsed icon. Redraws the card when a flag changed.
      public function setViewerFlags(endorsed:Boolean, tracked:Boolean) : void
      {
         if(endorsed == this.endorsedByUser && tracked == this.trackedByUser)
         {
            return;
         }
         this.endorsedByUser = endorsed;
         this.trackedByUser = tracked;
         this.refresh(this.thumbnail.currentImage);
      }

      // Sets the install label of the thumbnail as a text key ("card_installed", "card_update", "card_removed",
      // or "" for none).
      public function setBadge(text:String) : void
      {
         if(text == this.badgeText)
         {
            return;
         }
         this.badgeText = text;
         this.refresh(this.thumbnail.currentImage);
      }

      // Draws the card again after the texts changed.
      public function refreshTexts() : void
      {
         this.refresh(this.thumbnail.currentImage);
      }

      // Changes the thumbnail only; null shows the placeholder.
      public function setThumbnail(image:Object) : void
      {
         this.drawThumbnail(image);
      }

      private function refresh(image:Object) : void
      {
         if(this.mod == null || this.cardWidth == 0)
         {
            return;
         }
         var textSize:Number = Math.max(10,Math.round(TEXT_DESIGN_SIZE * this.cardScale));
         var sidePad:Number = Math.round(8 * this.cardScale);
         var nameCenterY:Number = this.thumbnailHeight + Math.round(15 * this.cardScale);
         ModText.place(this.nameField,sidePad - 2,nameCenterY - ModText.lineHeight(textSize) / 2,this.cardWidth - sidePad * 2 + 4,ModText.lineHeight(textSize));
         ModText.setFittedText(this.nameField,String(this.mod.name),WitcherTheme.CARD_NAME);
         this.drawThumbnail(image);
         this.drawStats(textSize,sidePad);
      }

      private function drawThumbnail(image:Object) : void
      {
         if(this.cardWidth == 0)
         {
            return;
         }
         this.thumbnail.setArea(this.cardWidth - 2,this.thumbnailHeight - 1);
         this.thumbnail.setImage(image);
      }

      // The install label on a dark plate at the bottom left of the thumbnail.
      private function drawBadge() : void
      {
         this.badgeField.visible = this.badgeText != "";
         if(this.badgeText == "")
         {
            return;
         }
         var size:Number = Math.max(9,Math.round(13 * this.cardScale));
         var lineH:Number = ModText.lineHeight(size);
         var padX:Number = Math.max(4,Math.round(7 * this.cardScale));
         var inset:Number = Math.max(3,Math.round(7 * this.cardScale));
         ModText.setSize(this.badgeField,size,WitcherTheme.SELECTION,1);
         ModText.setText(this.badgeField,Texts.get(this.badgeText),WitcherTheme.SELECTION);
         var textWidth:Number = Math.ceil(this.badgeField.textWidth);
         var plateWidth:Number = textWidth + padX * 2;
         var plateHeight:Number = lineH;
         var plateX:Number = 1 + inset;
         var plateY:Number = this.thumbnailHeight - inset - plateHeight;
         var g:* = this.icons.graphics;
         g.beginFill(WitcherTheme.WINDOW_BACKGROUND,0.88);
         g.drawRect(plateX,plateY,plateWidth,plateHeight);
         g.endFill();
         WitcherOrnament.outline(g,plateX,plateY,plateWidth,plateHeight,WitcherTheme.SELECTION,1);
         ModText.place(this.badgeField,plateX + padX - 2,plateY,textWidth + 6,lineH);
      }

      // Downloads, file size and endorsements. The pairs start at fixed thirds of the card width, like
      // the Witcher 3 card.
      private function drawStats(textSize:Number, sidePad:Number) : void
      {
         var lineH:Number = ModText.lineHeight(textSize);
         var iconSize:Number = Math.max(11,Math.round(19 * this.cardScale));
         var iconSlot:Number = Math.round(iconSize * 1.3);
         var iconGap:Number = Math.max(3,Math.round(7 * this.cardScale));
         var step:Number = Math.round(this.cardWidth * 0.341);
         var centerY:Number = Math.round(this.cardHeight * 218 / DESIGN_HEIGHT);
         ModText.setText(this.downloadsField,ModText.formatCompact(Number(this.mod.downloads) || 0),WitcherTheme.CARD_NAME);
         ModText.setText(this.sizeField,this.mod.fileSize != null ? ModText.formatFileSize(Number(this.mod.fileSize) || 0) : "-",WitcherTheme.CARD_NAME);
         var endorsedColor:uint = this.endorsedByUser ? WitcherTheme.SELECTION : WitcherTheme.CARD_NAME;
         ModText.setText(this.endorsementsField,ModText.formatCompact(Number(this.mod.endorsements) || 0),endorsedColor);
         var fields:Array = [this.downloadsField,this.sizeField,this.endorsementsField];
         var g:* = this.icons.graphics;
         g.clear();
         for(var i:int = 0; i < 3; i++)
         {
            var left:Number = sidePad + i * step;
            var iconX:Number = left + iconSlot / 2;
            if(i == 0)
            {
               WitcherOrnament.downloadIcon(g,iconX,centerY,iconSize,WitcherTheme.CARD_ICON,WitcherTheme.CARD_BODY);
            }
            else if(i == 1)
            {
               WitcherOrnament.databaseIcon(g,iconX,centerY,iconSize,WitcherTheme.CARD_ICON,WitcherTheme.CARD_BODY);
            }
            else
            {
               WitcherOrnament.thumbsUpIcon(g,iconX,centerY,iconSize,this.endorsedByUser ? WitcherTheme.SELECTION : WitcherTheme.CARD_ICON);
            }
            var field:TextField = fields[i] as TextField;
            var textWidth:Number = Math.ceil(field.textWidth);
            ModText.place(field,left + iconSlot + iconGap - 2,centerY - lineH / 2,textWidth + 6,lineH);
         }
         if(this.trackedByUser)
         {
            var markSize:Number = Math.max(14,Math.round(30 * this.cardScale));
            var markInset:Number = Math.max(3,Math.round(7 * this.cardScale));
            WitcherOrnament.trackedMark(g,this.cardWidth - 1 - markInset - markSize,1 + markInset,markSize,WitcherTheme.WINDOW_BACKGROUND,WitcherTheme.SELECTION);
         }
         this.drawBadge();
      }
   }
}

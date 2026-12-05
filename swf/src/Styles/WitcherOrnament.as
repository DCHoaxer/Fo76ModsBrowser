package Styles
{
   import flash.display.BitmapData;
   import flash.display.GradientType;
   import flash.display.Graphics;
   import flash.display.LineScaleMode;
   import flash.geom.Matrix;

   // Shapes of the mod browser window drawn with Graphics. Every function appends to the Graphics
   // object; the caller clears it. Nothing here is a copy of a game bitmap.
   public final class WitcherOrnament
   {

      public function WitcherOrnament()
      {
         super();
         throw new Error("WitcherOrnament is a static drawing library.");
      }

      // 1 px rectangle outline; x and y are the outer edge.
      public static function outline(target:Graphics, x:Number, y:Number, width:Number, height:Number, color:uint, alpha:Number) : void
      {
         target.lineStyle(1,color,alpha,true,LineScaleMode.NONE);
         target.drawRect(x + 0.5,y + 0.5,width - 1,height - 1);
         target.lineStyle();
      }

      // Rectangle outline path with a square piece cut out of each corner.
      private static function tracePanelPath(target:Graphics, x:Number, y:Number, width:Number, height:Number, notch:Number) : void
      {
         var right:Number = x + width;
         var bottom:Number = y + height;
         target.moveTo(x + notch,y);
         target.lineTo(right - notch,y);
         target.lineTo(right - notch,y + notch);
         target.lineTo(right,y + notch);
         target.lineTo(right,bottom - notch);
         target.lineTo(right - notch,bottom - notch);
         target.lineTo(right - notch,bottom);
         target.lineTo(x + notch,bottom);
         target.lineTo(x + notch,bottom - notch);
         target.lineTo(x,bottom - notch);
         target.lineTo(x,y + notch);
         target.lineTo(x + notch,y + notch);
         target.lineTo(x + notch,y);
      }

      // Panel of the mod page: radial gradient fill from the centre to the edges, a 1 px border and a
      // small square notch cut out of each corner.
      public static function framedPanel(target:Graphics, x:Number, y:Number, width:Number, height:Number, notch:Number, centerColor:uint, edgeColor:uint, borderColor:uint) : void
      {
         var box:Matrix = new Matrix();
         box.createGradientBox(width,height,0,x,y);
         target.beginGradientFill(GradientType.RADIAL,[centerColor,edgeColor],[1,1],[0,255],box);
         tracePanelPath(target,x,y,width,height,notch);
         target.endFill();
         target.lineStyle(1,borderColor,1,true,LineScaleMode.NONE);
         tracePanelPath(target,x + 0.5,y + 0.5,width - 1,height - 1,notch);
         target.lineStyle();
      }

      // White double-line selection frame. The outer line is 2 px, the inner line 1 px; the inner line
      // steps inward at each corner. (x, y, width, height) is the outer edge. inset is the distance of the
      // inner line from the outer edge, step the size of the corner notch of the inner line.
      public static function selectionFrame(target:Graphics, x:Number, y:Number, width:Number, height:Number, color:uint, inset:Number = 4, step:Number = 4) : void
      {
         target.lineStyle(2,color,1,true,LineScaleMode.NONE);
         target.drawRect(x + 1,y + 1,width - 2,height - 2);
         target.lineStyle(1,color,1,true,LineScaleMode.NONE);
         var left:Number = x + inset + 0.5;
         var top:Number = y + inset + 0.5;
         var right:Number = x + width - inset - 0.5;
         var bottom:Number = y + height - inset - 0.5;
         target.moveTo(left + step,top);
         target.lineTo(right - step,top);
         target.lineTo(right - step,top + step);
         target.lineTo(right,top + step);
         target.lineTo(right,bottom - step);
         target.lineTo(right - step,bottom - step);
         target.lineTo(right - step,bottom);
         target.lineTo(left + step,bottom);
         target.lineTo(left + step,bottom - step);
         target.lineTo(left,bottom - step);
         target.lineTo(left,top + step);
         target.lineTo(left + step,top + step);
         target.lineTo(left + step,top);
         target.lineStyle();
      }

      // Triangle that points left (direction -1) or right (direction 1).
      public static function sideArrow(target:Graphics, centerX:Number, centerY:Number, size:Number, direction:int, color:uint) : void
      {
         target.beginFill(color,1);
         target.moveTo(centerX + direction * size * 0.5,centerY);
         target.lineTo(centerX - direction * size * 0.4,centerY - size * 0.6);
         target.lineTo(centerX - direction * size * 0.4,centerY + size * 0.6);
         target.lineTo(centerX + direction * size * 0.5,centerY);
         target.endFill();
      }

      // Cloud with a down arrow, for the download count. The arrow is drawn in cutColor, the colour of the
      // surface behind the icon. The icon is about 1.3 x size wide and size high.
      public static function downloadIcon(target:Graphics, centerX:Number, centerY:Number, size:Number, color:uint, cutColor:uint) : void
      {
         var cy:Number = centerY + size * 0.04;
         target.beginFill(color,1);
         target.drawCircle(centerX - size * 0.36,cy + size * 0.1,size * 0.26);
         target.endFill();
         target.beginFill(color,1);
         target.drawCircle(centerX,cy - size * 0.1,size * 0.34);
         target.endFill();
         target.beginFill(color,1);
         target.drawCircle(centerX + size * 0.38,cy + size * 0.08,size * 0.27);
         target.endFill();
         target.beginFill(color,1);
         target.drawRect(centerX - size * 0.36,cy + size * 0.08,size * 0.74,size * 0.28);
         target.endFill();
         target.beginFill(cutColor,1);
         target.drawRect(centerX - size * 0.07,cy - size * 0.2,size * 0.14,size * 0.26);
         target.moveTo(centerX - size * 0.2,cy + size * 0.04);
         target.lineTo(centerX + size * 0.2,cy + size * 0.04);
         target.lineTo(centerX,cy + size * 0.26);
         target.lineTo(centerX - size * 0.2,cy + size * 0.04);
         target.endFill();
      }

      // Three stacked discs, for the file size. The gaps between the discs are drawn in cutColor.
      public static function databaseIcon(target:Graphics, centerX:Number, centerY:Number, size:Number, color:uint, cutColor:uint) : void
      {
         var width:Number = size * 0.9;
         var ellipseHeight:Number = size * 0.26;
         var pitch:Number = size * 0.28;
         var sideHeight:Number = size * 0.12;
         var top:Number = centerY - size * 0.46;
         var left:Number = centerX - width / 2;
         for(var disc:int = 2; disc >= 0; disc--)
         {
            var ellipseTop:Number = top + disc * pitch;
            target.beginFill(color,1);
            target.drawEllipse(left,ellipseTop + sideHeight,width,ellipseHeight);
            target.endFill();
            target.beginFill(color,1);
            target.drawRect(left,ellipseTop + ellipseHeight / 2,width,sideHeight);
            target.endFill();
            target.lineStyle(Math.max(1,size * 0.07),cutColor,1,true,LineScaleMode.NONE);
            target.beginFill(color,1);
            target.drawEllipse(left,ellipseTop,width,ellipseHeight);
            target.endFill();
            target.lineStyle();
         }
      }

      // Raised thumb on a cuff, for the endorsement count. About 1.1 x size wide.
      public static function thumbsUpIcon(target:Graphics, centerX:Number, centerY:Number, size:Number, color:uint) : void
      {
         var hand:Array = [-0.15,0.46,-0.15,0.0,0.05,-0.14,0.13,-0.44,0.26,-0.46,0.34,-0.34,0.3,-0.14,0.52,-0.14,0.6,-0.06,0.56,0.04,0.62,0.12,0.56,0.22,0.58,0.3,0.5,0.4,0.44,0.46];
         var shiftX:Number = centerX - size * 0.06;
         target.beginFill(color,1);
         target.drawRect(shiftX - size * 0.5,centerY - size * 0.02,size * 0.28,size * 0.48);
         target.endFill();
         target.beginFill(color,1);
         target.moveTo(shiftX + hand[0] * size,centerY + hand[1] * size);
         for(var i:int = 2; i < hand.length; i += 2)
         {
            target.lineTo(shiftX + hand[i] * size,centerY + hand[i + 1] * size);
         }
         target.lineTo(shiftX + hand[0] * size,centerY + hand[1] * size);
         target.endFill();
      }

      // Check mark in a dark rounded box, for a tracked mod. (x, y) is the top left corner of the box.
      // The check is a filled polygon so it needs no line caps.
      public static function trackedMark(target:Graphics, x:Number, y:Number, size:Number, boxColor:uint, checkColor:uint) : void
      {
         var check:Array = [0.20,0.52,0.32,0.40,0.44,0.52,0.70,0.26,0.82,0.38,0.44,0.76];
         target.beginFill(boxColor,0.88);
         target.drawRoundRect(x,y,size,size,size * 0.3,size * 0.3);
         target.endFill();
         target.beginFill(checkColor,1);
         target.moveTo(x + check[0] * size,y + check[1] * size);
         for(var i:int = 2; i < check.length; i += 2)
         {
            target.lineTo(x + check[i] * size,y + check[i + 1] * size);
         }
         target.lineTo(x + check[0] * size,y + check[1] * size);
         target.endFill();
      }

      // Calendar page with two rings and four day squares, for the date a mod was added.
      public static function calendarIcon(target:Graphics, centerX:Number, centerY:Number, size:Number, color:uint) : void
      {
         var width:Number = size * 0.9;
         var height:Number = size * 0.82;
         var left:Number = centerX - width / 2;
         var top:Number = centerY - height / 2 + size * 0.06;
         var line:Number = Math.max(1,size * 0.09);
         target.lineStyle(line,color,1,true,LineScaleMode.NONE);
         target.drawRect(left + line / 2,top + line / 2,width - line,height - line);
         target.lineStyle();
         target.beginFill(color,1);
         target.drawRect(left,top,width,size * 0.24);
         target.endFill();
         var ringWidth:Number = Math.max(1.5,size * 0.09);
         target.beginFill(color,1);
         target.drawRect(left + width * 0.26,top - size * 0.1,ringWidth,size * 0.2);
         target.drawRect(left + width * 0.7,top - size * 0.1,ringWidth,size * 0.2);
         target.endFill();
         var square:Number = Math.max(1.5,size * 0.1);
         target.beginFill(color,1);
         for(var row:int = 0; row < 2; row++)
         {
            for(var column:int = 0; column < 2; column++)
            {
               target.drawRect(left + width * (0.25 + column * 0.33),top + size * (0.37 + row * 0.2),square,square);
            }
         }
         target.endFill();
      }

      // Neutral thumbnail placeholder: a thin ring with a short line leaving it at the upper right.
      public static function placeholderArt(target:Graphics, x:Number, y:Number, width:Number, height:Number) : void
      {
         var radius:Number = Math.min(width,height) * 0.22;
         var centerX:Number = x + width / 2;
         var centerY:Number = y + height / 2;
         target.lineStyle(1.5,WitcherTheme.PLACEHOLDER_ART,0.9,true,LineScaleMode.NONE);
         target.drawCircle(centerX,centerY,radius);
         target.moveTo(centerX + radius * 0.72,centerY - radius * 0.72);
         target.lineTo(centerX + radius * 1.35,centerY - radius * 1.35);
         target.lineStyle();
      }

      // Fills the rectangle with the image, scaled to cover it and centered; the overhang is cropped.
      // image is a BitmapData, or a ThumbnailMosaic when the game cannot create bitmaps. A LoadedImage is
      // not drawn with Graphics; ImageView shows it as a display object.
      public static function coverFill(target:Graphics, image:Object, x:Number, y:Number, width:Number, height:Number) : void
      {
         if(image is ThumbnailMosaic)
         {
            ThumbnailMosaic(image).drawCover(target,x,y,width,height);
            return;
         }
         var bitmap:BitmapData = BitmapData(image);
         var scale:Number = Math.max(width / bitmap.width,height / bitmap.height);
         var box:Matrix = new Matrix();
         box.scale(scale,scale);
         box.translate(x + (width - bitmap.width * scale) / 2,y + (height - bitmap.height * scale) / 2);
         target.beginBitmapFill(bitmap,box,false,true);
         target.drawRect(x,y,width,height);
         target.endFill();
      }

      // Scroll thumb with the track line behind it.
      public static function scrollThumb(target:Graphics, x:Number, trackY:Number, trackHeight:Number, thumbY:Number, thumbHeight:Number, width:Number) : void
      {
         target.beginFill(WitcherTheme.SCROLL_TRACK,0.4);
         target.drawRect(x + width / 2 - 1,trackY,2,trackHeight);
         target.endFill();
         target.lineStyle(1,WitcherTheme.SCROLL_THUMB_BORDER,1,true,LineScaleMode.NONE);
         target.beginFill(WitcherTheme.SCROLL_THUMB,1);
         target.drawRoundRect(x,thumbY,width,thumbHeight,width,width);
         target.endFill();
         target.lineStyle();
      }

      // Rounded scroll thumb with a 1 px border, for the description of the mod page.
      public static function roundedThumb(target:Graphics, x:Number, y:Number, width:Number, height:Number, fillColor:uint, borderColor:uint) : void
      {
         target.lineStyle(1,borderColor,1,true,LineScaleMode.NONE);
         target.beginFill(fillColor,1);
         target.drawRoundRect(x + 0.5,y + 0.5,width - 1,height - 1,width * 0.6,width * 0.6);
         target.endFill();
         target.lineStyle();
      }
   }
}

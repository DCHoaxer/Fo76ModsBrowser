package
{
   import flash.display.Graphics;

   // A thumbnail kept as a grid of single-colour cells. ThumbnailStore builds it when the game cannot
   // create a BitmapData, so the picture can only be drawn with vector fills.
   public class ThumbnailMosaic
   {

      // Size of the picture the cells were averaged from.
      public var sourceWidth:int = 0;

      public var sourceHeight:int = 0;

      public var columns:int = 0;

      public var rows:int = 0;

      // columns * rows colours (0xRRGGBB), row by row.
      public var cells:Array = [];

      public function ThumbnailMosaic(sourceWidth:int, sourceHeight:int, columns:int, rows:int)
      {
         super();
         this.sourceWidth = sourceWidth;
         this.sourceHeight = sourceHeight;
         this.columns = columns;
         this.rows = rows;
         this.cells = new Array(columns * rows);
      }

      // Draws the cells scaled to cover the rectangle, centered; cells outside the rectangle are cut off
      // at its edges (the same placement as WitcherOrnament.coverFill uses for a bitmap). Cell edges are
      // rounded to whole pixels, so neighbouring rectangles share an edge without a seam, and equal
      // colours next to each other in a row are drawn as one rectangle.
      public function drawCover(target:Graphics, x:Number, y:Number, width:Number, height:Number) : void
      {
         var scale:Number = Math.max(width / this.sourceWidth,height / this.sourceHeight);
         var left:Number = x + (width - this.sourceWidth * scale) / 2;
         var top:Number = y + (height - this.sourceHeight * scale) / 2;
         var cellWidth:Number = this.sourceWidth * scale / this.columns;
         var cellHeight:Number = this.sourceHeight * scale / this.rows;
         var right:Number = x + width;
         var bottom:Number = y + height;
         for(var row:int = 0; row < this.rows; row++)
         {
            var top0:Number = Math.max(y,Math.round(top + row * cellHeight));
            var bottom0:Number = Math.min(bottom,Math.round(top + (row + 1) * cellHeight));
            if(bottom0 <= top0)
            {
               continue;
            }
            var column:int = 0;
            while(column < this.columns)
            {
               var color:uint = this.cells[row * this.columns + column];
               var runEnd:int = column + 1;
               while(runEnd < this.columns && uint(this.cells[row * this.columns + runEnd]) == color)
               {
                  runEnd++;
               }
               var left0:Number = Math.max(x,Math.round(left + column * cellWidth));
               var right0:Number = Math.min(right,Math.round(left + runEnd * cellWidth));
               if(right0 > left0)
               {
                  target.beginFill(color,1);
                  target.drawRect(left0,top0,right0 - left0,bottom0 - top0);
                  target.endFill();
               }
               column = runEnd;
            }
         }
      }
   }
}

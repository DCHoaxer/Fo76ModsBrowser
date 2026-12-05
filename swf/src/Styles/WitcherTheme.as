package Styles
{
   // Colours of the mod browser window. The layout follows two screenshots of the Witcher 3
   // Mods browser. Borders use the Fallout 76 cream #FFFCC9, backgrounds are dark grey, and text is
   // cream to neutral grey.
   public final class WitcherTheme
   {

      // Window and dim layer behind it.
      public static const WINDOW_BACKGROUND:uint = 0x1a1a1a;

      public static const WINDOW_BACKGROUND_ALPHA:Number = 0.96;

      public static const DIM_LAYER:uint = 0x000000;

      // Top bar plates of the list page.
      public static const PLATE_BACKGROUND:uint = 0x2b2b2b;

      public static const PLATE_ACTIVE_BACKGROUND:uint = 0x4a4a46;

      public static const PLATE_TEXT:uint = 0xd9d6bd;

      public static const PLATE_TEXT_ACTIVE:uint = 0xfffcc9;

      public static const FOUND_TEXT:uint = 0xd9d6bd;

      // Card of the list page.
      public static const CARD_BODY:uint = 0x262626;

      public static const CARD_BORDER:uint = 0xfffcc9;

      public static const CARD_NAME:uint = 0xf2efd2;

      public static const CARD_ICON:uint = 0xd9d6bd;

      public static const THUMBNAIL_PLACEHOLDER:uint = 0x202020;

      public static const PLACEHOLDER_ART:uint = 0x5a5a52;

      public static const SELECTION:uint = 0xfffcc9;

      // Paginator boxes.
      public static const PANEL:uint = 0x202020;

      public static const BORDER:uint = 0xfffcc9;

      // Filter panel that slides in over the grid.
      public static const FILTER_BACKGROUND:uint = 0x141414;

      // Brown tint behind the applied category and under the cursor.
      public static const FILTER_TINT:uint = 0x3a3a36;

      public static const FILTER_TITLE:uint = 0xe6e2b8;

      public static const TEXT_NORMAL:uint = 0xbdb99e;

      public static const FILTER_SELECTED_TEXT:uint = 0xfffcc9;

      public static const TEXT_TAN:uint = 0xe6e2b8;

      public static const ERROR:uint = 0xb0473a;

      // Hint plates (footer of the list page and bottom of the mod page).
      public static const HINT_PLATE:uint = 0x262626;

      public static const HINT_BORDER:uint = 0xfffcc9;

      public static const HINT_KEY:uint = 0xfffcc9;

      public static const HINT_LABEL:uint = 0xd9d6bd;

      // Panels of the mod page.
      public static const PAGE_BORDER:uint = 0xfffcc9;

      public static const PAGE_CENTER:uint = 0x2a2a2a;

      public static const PAGE_EDGE:uint = 0x1a1a1a;

      public static const PAGE_TITLE:uint = 0xfffcc9;

      public static const IMAGE_BACKGROUND:uint = 0x141414;

      public static const ROW_LINE:uint = 0x4a4a46;

      public static const ROW_LABEL:uint = 0xbdb99e;

      public static const ROW_VALUE:uint = 0xe6e2c4;

      // Same colour as the mod page icons (STATS_VALUE).
      public static const TAG_FILL:uint = 0xe6e2c4;

      public static const TAG_BORDER:uint = 0xfffcc9;

      public static const TAG_TEXT:uint = 0x1a1a1a;

      public static const TAG_MORE:uint = 0xd9d6bd;

      public static const DESCRIPTION_TEXT:uint = 0xd0cdb8;

      public static const SCROLL_THUMB:uint = 0x2e2e2e;

      public static const SCROLL_THUMB_BORDER:uint = 0xfffcc9;

      public static const SCROLL_TRACK:uint = 0x3a3a3a;

      public static const STATS_LINE:uint = 0xfffcc9;

      public static const STATS_HEADER:uint = 0x141414;

      public static const STATS_LABEL:uint = 0xbdb99e;

      public static const STATS_VALUE:uint = 0xe6e2c4;

      // Colour of the arrow cut out of the download icon on the mod page.
      public static const PAGE_ICON_CUT:uint = 0x222222;

      public function WitcherTheme()
      {
         super();
         throw new Error("WitcherTheme is a constant list.");
      }
   }
}

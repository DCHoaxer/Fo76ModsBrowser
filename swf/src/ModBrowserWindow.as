package
{
   import Shared.AS3.MenuComponent;
   import Styles.ModText;
   import Styles.WitcherOrnament;
   import Styles.WitcherTheme;
   import flash.display.GradientType;
   import flash.display.Shape;
   import flash.display.Sprite;
   import flash.events.Event;
   import flash.events.KeyboardEvent;
   import flash.events.MouseEvent;
   import flash.geom.Matrix;
   import flash.geom.Point;
   import flash.geom.Rectangle;
   import flash.text.TextField;
   import flash.ui.Keyboard;
   import flash.utils.getTimer;

   // Window for the mod browser, laid out like the Witcher 3 Mods browser. The list page has a top bar
   // (a "Show filters" plate, "Found N mods", four sort plates), a 5 x 3 card grid, a paginator and
   // a footer with hint plates. The filter panel slides in from the left over the grid. Enter on a card
   // opens the mod page (ModDetails) in place of the list page. With a logged-in Nexus account the top bar
   // shows the account, cards of tracked and endorsed mods are marked, and the mod page has endorse
   // and track actions (keys V and T, pad Y and X, a click on the plate), and an Install plate (key I,
   // Enter, pad A) that opens the install overlay (InstallPanel) in the mod page. Cards of installed mods
   // carry a label. The "Installed" plate of the top bar (key L) switches the grid to the installed mods.
   // ModBrowser owns the account, viewer and install data and pushes it in with setAccount, setViewerState,
   // setPendingAction, setInstallState, setModFiles and setInstallProgress.
   //
   // It is a Shared.AS3.MenuComponent of the game, so root1.changeActiveComponent(window) gives it stage
   // focus. The game's Back handling hides it. The class is compiled against stubs in externs/ and links
   // to the game's own definitions at run time.
   //
   // The window covers 75% of the stage and is centered. A black layer behind it covers the whole stage
   // and takes the mouse clicks. Sizes come from the window size (applyLayout), which runs again only
   // when the size changes. Selection, focus and page changes set text and redraw shapes; the 15 cards and
   // the field pools are created once. Text is assigned with TextField.text, so mod names and summaries
   // need no escaping.
   //
   // Selection, the filter panel and the mod page live in this class. Requests (sort, category, page,
   // details) go to actionHandler(action:String, item:Object) with the ModBrowserAction names.
   public class ModBrowserWindow extends MenuComponent
   {

      public static const FOCUS_GRID:String = "grid";

      public static const FOCUS_FILTER:String = "filter";

      public static const AREA_SORT:String = "sort";

      public static const AREA_CATEGORY:String = "category";

      public static const AREA_CARD:String = "card";

      public static const AREA_PAGER:String = "pager";

      public static const AREA_FILTER_BUTTON:String = "filterButton";

      public static const AREA_FILTER_PANEL:String = "filterPanel";

      public static const AREA_OUTSIDE_PANEL:String = "outsidePanel";

      public static const AREA_GALLERY:String = "gallery";

      // An endorse or track plate of the mod page; item.action is ModDetails.HINT_ENDORSE or HINT_TRACK.
      public static const AREA_HINT_ACTION:String = "hintAction";

      public static const AREA_INSTALLED:String = "installed";

      // The account label of the top bar while the plugin offers the login.
      public static const AREA_ACCOUNT:String = "account";

      // Rows, hint plates, the rest of the panel and the dark layer around it of the install overlay.
      public static const AREA_INSTALL_ROW:String = "installRow";

      public static const AREA_INSTALL_HINT:String = "installHint";

      public static const AREA_INSTALL_PANEL:String = "installPanel";

      public static const AREA_INSTALL_OUTSIDE:String = "installOutside";

      public static const GRID_COLUMNS:int = 5;

      public static const GRID_ROWS:int = 3;

      public static const GRID_CARDS:int = 15;

      // Enter that selected the MODS entry can arrive again as a key event on the window.
      private static const ENTER_IGNORE_MS:int = 400;

      private static const FADE_IN_MS:int = 150;

      private static const SLIDE_MS:int = 200;

      // One selection pulse: alpha 1.0 -> 0.4 -> 1.0 over 35 frames at 30 fps.
      private static const PULSE_PERIOD_MS:int = 1167;

      private static const PULSE_MIN_ALPHA:Number = 0.4;

      // Used when the stage size reads 0.
      private static const FALLBACK_STAGE_WIDTH:Number = 1920;

      private static const FALLBACK_STAGE_HEIGHT:Number = 1080;

      // Share of the stage width and height the window covers. 1 is full screen, like the Witcher 3 mod browser.
      private static const WINDOW_FRACTION:Number = 1;

      private static const DIM_ALPHA:Number = 0.75;

      private static const SELECTION_GROW:Number = 4;

      // The filter panel of the Witcher 3 mod browser is 600 px wide at 1920.
      private static const FILTER_DESIGN_WIDTH:Number = 600;

      private static const FILTER_SHADOW_WIDTH:Number = 26;

      // Witcher 3 list page sizes at 1920 x 1080: five cards of 299 and four gaps of 11.
      private static const DESIGN_GRID_WIDTH:Number = 1539;

      private static const DESIGN_CARD_GAP:Number = 11;

      // Vertical sizes around the grid: top margin, plate row, gap to the grid, gap to the paginator,
      // paginator, gap to the hints, hint row, bottom margin. The grid itself is 3 cards and 2 gaps.
      private static const DESIGN_TOP_MARGIN:Number = 12;

      private static const DESIGN_PLATE_HEIGHT:Number = 36;

      private static const DESIGN_BAR_GAP:Number = 18;

      private static const DESIGN_PAGER_GAP:Number = 8;

      private static const DESIGN_PAGER_HEIGHT:Number = 28;

      private static const DESIGN_FOOTER_GAP:Number = 6;

      private static const DESIGN_FOOTER_HEIGHT:Number = 36;

      private static const DESIGN_BOTTOM_MARGIN:Number = 10;

      private static const MIN_SIDE_MARGIN:Number = 24;

      private static const KEY_Q:uint = 81;

      private static const KEY_E:uint = 69;

      private static const KEY_F:uint = 70;

      private static const KEY_V:uint = 86;

      private static const KEY_T:uint = 84;

      private static const KEY_I:uint = 73;

      private static const KEY_C:uint = 67;

      private static const KEY_L:uint = 76;

      private static const KEY_N:uint = 78;

      // How long the error of a failed endorse or track request stays above the plates.
      private static const ACTION_ERROR_MS:int = 6000;

      // Text keys of the sort plates of the top bar, left to right. The order matches ModBrowser.SORT_KEYS.
      private static const SORT_TEXT_KEYS:Array = ["sort_new","sort_updated","sort_downloads","sort_popular"];

      private static const DEFAULT_SORT_INDEX:int = 3;

      // Hint entries: keyboard key text, pad key text, text key of the label. An empty key text hides the
      // entry in that mode. A key text that starts with "hint_key_" is a text key too (a word such as
      // "Arrows"); the other key texts are key and pad button names and are not translated. The texts are
      // looked up each time the footer is drawn, so setTexts changes them.
      private static const GRID_HINTS:Array = [
         ["hint_key_arrows","LS","hint_select"],
         ["Enter","A","hint_details"],
         ["F","X","hint_filters"],
         ["Q/E","LT/RT","hint_sort"],
         ["PgUp/PgDn","LB/RB","hint_page"],
         ["L","","hint_installed"],
         ["Esc","B","hint_back"]
      ];

      private static const FILTER_HINTS:Array = [
         ["hint_key_up_down","LS","hint_select"],
         ["Enter","A","hint_apply"],
         ["Esc","B","hint_close"]
      ];

      private var dimLayer:Sprite = null;

      private var backgroundGraphics:Sprite = null;

      // Everything that the mod page replaces.
      private var gridArea:Sprite = null;

      private var topBarGraphics:Sprite = null;

      private var filtersField:TextField = null;

      private var countField:TextField = null;

      private var accountField:TextField = null;

      private var sortFields:Array = [];

      private var installedField:TextField = null;

      private var cardLayer:Sprite = null;

      private var cards:Array = [];

      private var gridFrame:Sprite = null;

      private var pagerGraphics:Sprite = null;

      private var pagerField:TextField = null;

      private var emptyField:TextField = null;

      private var details:ModDetails = null;

      // The install overlay, drawn over the mod page.
      private var installPanel:InstallPanel = null;

      private var footerHints:HintRow = null;

      private var statusField:TextField = null;

      private var noticeField:TextField = null;

      // The filter panel and its parts, in panel coordinates. The panel container slides.
      private var filterPanel:Sprite = null;

      private var filterShadow:Shape = null;

      private var filterBackground:Shape = null;

      private var categoryGraphics:Shape = null;

      private var filterTitleField:TextField = null;

      private var categoryFields:Array = [];

      private var filterFrame:Sprite = null;

      private var categories:Array = [];

      // Category the filter list cursor is on, and the category the shown page was requested with.
      private var categoryCursor:int = 0;

      private var appliedCategory:int = 0;

      private var categoryTop:int = 0;

      private var hoverCategory:int = -1;

      private var mods:Array = [];

      private var selectedIndex:int = 0;

      private var sortIndexValue:int = DEFAULT_SORT_INDEX;

      private var filterOpen:Boolean = false;

      // 0 when the filter panel is out of sight, 1 when it is fully in.
      private var slide:Number = 0;

      private var slideFrom:Number = 0;

      private var slideTo:Number = 0;

      private var slideStartedAt:int = 0;

      private var sliding:Boolean = false;

      private var detailsOpen:Boolean = false;

      // True while the install overlay is open; it is only open on the mod page.
      private var installOpen:Boolean = false;

      // True while the grid shows the installed mods; the "Installed" plate is lit and no sort plate is.
      private var installedMode:Boolean = false;

      // modId -> the installed entry of setInstallState, and modId -> true for the mods waiting for removal.
      private var installedById:Object = {};

      private var removedIds:Object = {};

      // The mod shown on the mod page; a page that arrives while it is open does not change it.
      private var detailsMod:Object = null;

      private var swallowEscapeUp:Boolean = false;

      // True when an Esc press closed a layer (install overlay, mod page or filter panel). In a world the
      // game also turns the release of that Esc into its Back; ModBrowser then makes the window active again
      // without closing a second layer. Cleared by ModBrowser.
      public var escapeLayerClosed:Boolean = false;

      // getTimer() of the last Esc press or release that reached the window.
      public var lastEscapeEventAt:int = 0;

      // Receives one line per Esc event for the [esc] log; null when nothing listens.
      public var onTrace:Function = null;

      private var enterAcceptedAt:int = 0;

      private var fadeStartedAt:int = 0;

      private var fading:Boolean = false;

      private var pulsing:Boolean = false;

      private var listenedStage:* = null;

      // Text state kept so a size change can lay everything out again.
      private var totalValue:int = 0;

      private var emptyText:String = "";

      private var pageIndexValue:int = 0;

      private var pageCountValue:int = 0;

      // Set when Left or Right at the edge of the grid asked for the next or previous page: the card the
      // new page selects (the same row, at the other edge). -1 when no such request is open.
      private var pageEdgeRow:int = -1;

      private var pageEdgeColumn:int = -1;

      private var statusText:String = "";

      private var statusIsError:Boolean = false;

      private var nativeReady:Boolean = false;

      // True while a pad is connected (setPadConnected) or after a pad button: the hints show pad buttons.
      private var gamepadMode:Boolean = false;

      // Account state from setAccount. accountKnown is false until the plugin sent it.
      private var accountKnown:Boolean = false;

      private var accountLoggedIn:Boolean = false;

      private var accountName:String = "";

      private var accountPremium:Boolean = false;

      private var accountError:String = "";

      // The login part of setAccount: the plugin offers the browser login, it runs, and the account
      // is an OAuth login that N logs out.
      private var loginAvailable:Boolean = false;

      private var loginPending:Boolean = false;

      private var loginCanLogOut:Boolean = false;

      // Where the account label was drawn; empty while it is hidden.
      private var accountRect:Rectangle = new Rectangle();

      // modId -> true for the endorsed and the tracked mods; the objects belong to ModBrowser.
      private var endorsedIds:Object = {};

      private var trackedIds:Object = {};

      // The running endorse or track request ("" for none) and its mod.
      private var pendingAction:String = "";

      private var pendingModId:int = -1;

      // getTimer() value at which the action error is removed; 0 when none is shown.
      private var actionErrorUntil:int = 0;

      // Geometry in window coordinates, set by applyLayout.
      private var panelWidth:Number = 0;

      private var panelHeight:Number = 0;

      private var unit:Number = 1;

      private var listScale:Number = 1;

      private var margin:Number = 0;

      private var filterWidth:Number = 0;

      private var barY:Number = 0;

      private var plateHeight:Number = 0;

      private var gridX:Number = 0;

      private var gridY:Number = 0;

      private var gridWidth:Number = 0;

      private var cardWidth:Number = 0;

      private var cardHeight:Number = 0;

      private var cardGap:Number = 0;

      private var pagerY:Number = 0;

      private var pagerSize:Number = 0;

      private var footerCenterY:Number = 0;

      private var listTop:Number = 0;

      private var categoryItemHeight:Number = 0;

      private var visibleCategories:int = 1;

      private var filtersRect:Rectangle = new Rectangle();

      private var sortRects:Array = [];

      private var installedRect:Rectangle = new Rectangle();

      private var pagerPreviousRect:Rectangle = new Rectangle();

      private var pagerNextRect:Rectangle = new Rectangle();

      // Called with (action, item). Actions are the ModBrowserAction constants.
      public var actionHandler:Function = null;

      private var recentKeys:Array = [];

      // Source of the thumbnail images (BitmapData or ThumbnailMosaic). Set by ModBrowser; null in a bare window.
      public var thumbnails:ThumbnailStore = null;

      public function ModBrowserWindow()
      {
         super();
         this.name = "ModBrowserWindow";
         this.mouseEnabled = true;
         // With mouseChildren off the window is the event target for every click on its panel and on
         // the dim layer, and localX/localY are window coordinates.
         this.mouseChildren = false;
         this.visible = false;
         this.createWindowRoot();
         this.addEventListener(KeyboardEvent.KEY_DOWN,this.onKeyDown);
         this.addEventListener(MouseEvent.CLICK,this.onMouseClick);
         this.addEventListener(MouseEvent.MOUSE_WHEEL,this.onMouseWheel);
         this.addEventListener(MouseEvent.MOUSE_MOVE,this.onMouseMove);
         this.addEventListener(MouseEvent.ROLL_OUT,this.onMouseLeave);
         this.addEventListener(Event.ADDED_TO_STAGE,this.onAddedToStage);
         this.addEventListener(Event.REMOVED_FROM_STAGE,this.onRemovedFromStage);
      }

      // Sizes the window to 75% of the stage and centers it. The stage rectangle is converted into the
      // coordinate space of the parent, because the loaded SWF or root1 can be scaled. The dim layer
      // covers the whole stage rectangle.
      public function placeInStage() : void
      {
         var stageWidth:Number = this.stage != null ? this.stage.stageWidth : 0;
         var stageHeight:Number = this.stage != null ? this.stage.stageHeight : 0;
         if(!(stageWidth > 0) || !(stageHeight > 0))
         {
            stageWidth = FALLBACK_STAGE_WIDTH;
            stageHeight = FALLBACK_STAGE_HEIGHT;
         }
         var corner1:Point = new Point(0,0);
         var corner2:Point = new Point(stageWidth,stageHeight);
         if(this.parent != null && this.stage != null)
         {
            corner1 = this.parent.globalToLocal(corner1);
            corner2 = this.parent.globalToLocal(corner2);
         }
         var left:Number = Math.min(corner1.x,corner2.x);
         var top:Number = Math.min(corner1.y,corner2.y);
         var areaWidth:Number = Math.abs(corner2.x - corner1.x);
         var areaHeight:Number = Math.abs(corner2.y - corner1.y);
         var width:Number = Math.round(areaWidth * WINDOW_FRACTION);
         var height:Number = Math.round(areaHeight * WINDOW_FRACTION);
         this.x = Math.round(left + (areaWidth - width) * 0.5);
         this.y = Math.round(top + (areaHeight - height) * 0.5);
         this.dimLayer.graphics.clear();
         this.dimLayer.graphics.beginFill(WitcherTheme.DIM_LAYER,DIM_ALPHA);
         this.dimLayer.graphics.drawRect(left - this.x,top - this.y,areaWidth,areaHeight);
         this.dimLayer.graphics.endFill();
         if(width != this.panelWidth || height != this.panelHeight)
         {
            this.applyLayout(width,height);
         }
      }

      // Called each time the window is opened. The Enter key that opened it must not act, the window
      // fades in, the selection pulse starts, and a mod page or filter panel left open by a close that
      // did not go through closeTopLayer is dropped. An Esc release that never arrived no longer blocks Esc.
      public function markOpened(now:int) : void
      {
         this.enterAcceptedAt = now + ENTER_IGNORE_MS;
         this.fadeStartedAt = now;
         this.alpha = 0;
         this.swallowEscapeUp = false;
         this.closeDetails();
         this.filterOpen = false;
         this.addEscapeListeners();
         if(this.sliding)
         {
            this.sliding = false;
            this.removeEventListener(Event.ENTER_FRAME,this.onSlideFrame);
         }
         this.slide = 0;
         this.placeFilterPanel();
         this.updateCategories();
         this.updateSelection();
         this.layoutFooter();
         if(!this.fading)
         {
            this.fading = true;
            this.addEventListener(Event.ENTER_FRAME,this.onFadeFrame);
         }
         this.startPulse();
      }

      // Starts the selection pulse if it stopped. onPulseFrame stops it on the first frame the window is hidden.
      public function startPulse() : void
      {
         if(!this.pulsing)
         {
            this.pulsing = true;
            this.addEventListener(Event.ENTER_FRAME,this.onPulseFrame);
         }
      }

      public function get focus() : String
      {
         return this.filterOpen ? FOCUS_FILTER : FOCUS_GRID;
      }

      public function get isDetailsOpen() : Boolean
      {
         return this.detailsOpen;
      }

      public function get isFilterOpen() : Boolean
      {
         return this.filterOpen;
      }

      public function get isInstallOpen() : Boolean
      {
         return this.installOpen;
      }

      // True from an Esc press that reached the window until its release.
      public function get isEscapeHeld() : Boolean
      {
         return this.swallowEscapeUp;
      }

      // The layer Esc closes next: "install", "details", "filters", or "grid" when none is open.
      public function get topLayerName() : String
      {
         return this.installOpen ? "install" : (this.detailsOpen ? "details" : (this.filterOpen ? "filters" : "grid"));
      }

      private function traceEscape(text:String) : void
      {
         if(this.onTrace != null)
         {
            this.onTrace(text);
         }
      }

      // An Esc press on the window closed the named layer.
      private function noteEscapeClosedLayer(layer:String) : void
      {
         this.escapeLayerClosed = true;
         this.lastEscapeEventAt = getTimer();
         this.traceEscape("esc down: closed " + layer);
      }

      // The modId of the open install overlay, or -1.
      public function get installModId() : int
      {
         return this.installOpen ? this.installPanel.modId : -1;
      }

      // The stage of the last install progress shown in the overlay, "none" when there is none.
      public function get installStage() : String
      {
         return this.installOpen ? this.installPanel.stageName : "none";
      }

      // True when the open mod page has received the plugin's answer (or the note that there is none).
      public function get detailsLoaded() : Boolean
      {
         return this.detailsOpen && this.details.detailsLoaded;
      }

      // The modId of the open mod page, or -1.
      public function get detailsModId() : int
      {
         return this.detailsOpen ? this.details.modId : -1;
      }

      public function get sortIndex() : int
      {
         return this.sortIndexValue;
      }

      public function set sortIndex(value:int) : void
      {
         this.sortIndexValue = Math.max(0,Math.min(SORT_TEXT_KEYS.length - 1,value));
         this.updateTopBar();
      }

      public function get sortCount() : int
      {
         return SORT_TEXT_KEYS.length;
      }

      // Index of the category the page was requested with (0 is "All").
      public function get categoryIndex() : int
      {
         return this.appliedCategory;
      }

      public function get categoryCount() : int
      {
         return this.categories.length;
      }

      public function get modCount() : int
      {
         return this.mods.length;
      }

      // The mod of the mod page while it is open, otherwise the selected card.
      public function get selectedMod() : Object
      {
         if(this.detailsOpen)
         {
            return this.detailsMod;
         }
         if(this.selectedIndex < 0 || this.selectedIndex >= this.mods.length)
         {
            return null;
         }
         return this.mods[this.selectedIndex] as Object;
      }

      // names must already contain the entry for "All" first; its text is not used, updateCategories draws
      // the translated "All" in its place.
      public function setCategories(names:Array) : void
      {
         this.categories = names != null ? names.concat() : [];
         this.appliedCategory = Math.max(0,Math.min(this.categories.length - 1,this.appliedCategory));
         this.categoryCursor = Math.max(0,Math.min(this.categories.length - 1,this.categoryCursor));
         this.categoryTop = 0;
         this.scrollCategoryIntoView();
         this.updateCategories();
      }

      // Draws every text again after Texts.load changed the language: the top bar, the filter panel, the
      // footer, the card labels, the mod page and the install overlay. The texts that arrive from the
      // plugin (status, empty text, account error) are set again by ModBrowser.
      public function refreshTexts() : void
      {
         ModText.setText(this.filterTitleField,Texts.get("filter_title"),WitcherTheme.FILTER_TITLE);
         this.layoutTopBar();
         this.updateCategories();
         this.updateEmptyText();
         this.layoutFooter();
         for each(var card:ModCard in this.cards)
         {
            if(card.visible)
            {
               card.refreshTexts();
            }
         }
         this.details.refreshTexts();
         this.installPanel.refreshTexts();
      }

      // Marks the category of the shown page. The cursor follows unless the user is moving in the list.
      public function setAppliedCategory(index:int) : void
      {
         if(this.categories.length == 0)
         {
            return;
         }
         this.appliedCategory = Math.max(0,Math.min(this.categories.length - 1,index));
         if(!this.filterOpen)
         {
            this.categoryCursor = this.appliedCategory;
            this.scrollCategoryIntoView();
         }
         this.updateCategories();
      }

      // Shows up to GRID_CARDS mods. keepSelection keeps the selected card for a refresh of the same page.
      public function setMods(items:Array, keepSelection:Boolean) : void
      {
         this.mods = items != null ? items.slice(0,GRID_CARDS) : [];
         if(!keepSelection)
         {
            this.selectedIndex = this.pageEdgeRow >= 0 ? this.pageEdgeRow * GRID_COLUMNS + this.pageEdgeColumn : 0;
         }
         this.pageEdgeRow = -1;
         this.pageEdgeColumn = -1;
         this.selectedIndex = Math.max(0,Math.min(this.mods.length - 1,this.selectedIndex));
         this.updateCards();
         this.updateEmptyText();
      }

      // count -1 hides the "Found N mods" text, while the total of the list is not known.
      public function setTotal(count:int) : void
      {
         this.totalValue = count;
         this.layoutTopBar();
      }

      public function setEmptyText(text:String) : void
      {
         this.emptyText = text;
         this.updateEmptyText();
      }

      // pageIndex is zero-based; pageCount 0 means no page has arrived.
      public function setPaging(pageIndex:int, pageCount:int) : void
      {
         this.pageIndexValue = pageIndex;
         this.pageCountValue = pageCount;
         this.updatePager();
      }

      public function setStatus(text:String, isError:Boolean) : void
      {
         this.statusText = text;
         this.statusIsError = isError;
         this.layoutFooter();
      }

      // False while one of the native functions is missing; the hints are replaced by a notice.
      public function setNativeReady(ready:Boolean) : void
      {
         if(ready == this.nativeReady)
         {
            return;
         }
         this.nativeReady = ready;
         this.layoutFooter();
      }

      // True after a button arrived through onGamepadButton: the hints show pad button names.
      // A key that only a keyboard produces (Q, E, F, PageUp, PageDown) switches back to key names.
      public function setGamepadMode(value:Boolean) : void
      {
         if(value == this.gamepadMode)
         {
            return;
         }
         this.gamepadMode = value;
         if(this.footerHints != null)
         {
            this.footerHints.padGlyphs = value;
         }
         this.details.setGamepadMode(value);
         this.installPanel.setGamepadMode(value);
         this.layoutFooter();
      }

      // The Nexus account of the login or API key. error is the text the plugin gives when the key was
      // rejected or the login failed; it replaces the account label in the top bar. The last three
      // arguments are the login part (see the fields above).
      public function setAccount(loggedIn:Boolean, name:String, premium:Boolean, error:String, available:Boolean = false, pending:Boolean = false, canLogOut:Boolean = false) : void
      {
         this.accountKnown = true;
         this.accountLoggedIn = loggedIn;
         this.accountName = name;
         this.accountPremium = premium;
         this.accountError = error;
         this.loginAvailable = available;
         this.loginPending = pending;
         this.loginCanLogOut = canLogOut;
         this.layoutTopBar();
         this.updateViewerState();
      }

      // The endorsed and tracked mod sets (modId -> true). Redraws the cards and the mod page.
      public function setViewerState(endorsed:Object, tracked:Object) : void
      {
         this.endorsedIds = endorsed;
         this.trackedIds = tracked;
         this.updateViewerState();
      }

      // Marks the request that is running for a mod; action "" ends it. A new request removes the
      // error of the previous one.
      public function setPendingAction(modId:int, action:String) : void
      {
         this.pendingModId = modId;
         this.pendingAction = action;
         if(action != "")
         {
            this.actionErrorUntil = 0;
            this.details.setActionError("");
         }
         this.updateDetailsViewer();
      }

      // Shows the error of a failed request above the plates of the open mod page for ACTION_ERROR_MS.
      public function showActionError(text:String) : void
      {
         if(!this.detailsOpen)
         {
            return;
         }
         this.actionErrorUntil = getTimer() + ACTION_ERROR_MS;
         this.details.setActionError(text);
      }

      // True while the grid shows the installed mods.
      public function setInstalledMode(on:Boolean) : void
      {
         if(on == this.installedMode)
         {
            return;
         }
         this.installedMode = on;
         this.layoutTopBar();
      }

      // The installed mods (modId -> entry of setInstallState) and the mods waiting for removal
      // (modId -> true). Both replace the previous ones. Redraws the card labels, the Install plate and
      // the Uninstall row of the open overlay.
      public function setInstallState(installed:Object, removed:Object) : void
      {
         this.installedById = installed;
         this.removedIds = removed;
         for each(var card:ModCard in this.cards)
         {
            if(card.visible)
            {
               card.setBadge(this.installBadge(card.modId));
            }
         }
         this.updateDetailsInstall();
         if(this.installOpen)
         {
            this.installPanel.setInstalledEntry(this.installedById[this.installPanel.modId] as Object);
         }
      }

      // The files of the mod of the open overlay (setModFiles). Ignored for another mod.
      public function setModFiles(info:Object) : void
      {
         if(this.installOpen && int(Number(info.modId) || 0) == this.installPanel.modId)
         {
            this.installPanel.setFiles(info);
         }
      }

      // The plugin cannot list files: text goes into the overlay.
      public function setModFilesError(text:String) : void
      {
         if(this.installOpen)
         {
            this.installPanel.setFilesError(text);
         }
      }

      // A progress event of the install (setInstallProgress). Ignored for another mod.
      public function setInstallProgress(info:Object) : void
      {
         if(this.installOpen && int(Number(info.modId) || 0) == this.installPanel.modId)
         {
            this.installPanel.setProgress(info);
         }
      }

      // The overlay was opened for a mod whose install is still running after a cancel request: the last
      // progress is shown with the cancel request marked, in place of the file list.
      public function showRunningInstall(info:Object) : void
      {
         if(this.installOpen)
         {
            this.installPanel.setProgress(info);
            this.installPanel.markCancelRequested();
         }
      }

      // The plugin cannot start or cancel an install: text goes into the overlay as an error.
      public function setInstallError(text:String) : void
      {
         if(this.installOpen)
         {
            this.installPanel.setProgressError(text);
         }
      }

      // Asks ModBrowser to endorse the open mod or remove its endorsement. Does nothing outside the
      // mod page or without a logged-in account.
      public function toggleEndorsement() : void
      {
         this.requestViewerAction(ModBrowserAction.ENDORSE_TOGGLE);
      }

      // Asks ModBrowser to track the open mod or stop tracking it.
      public function toggleTracking() : void
      {
         this.requestViewerAction(ModBrowserAction.TRACK_TOGGLE);
      }

      // Opens the filter panel, or closes it without applying the category under the cursor.
      public function toggleFilters() : void
      {
         if(this.detailsOpen)
         {
            return;
         }
         if(this.filterOpen)
         {
            this.closeFilters();
         }
         else
         {
            this.openFilters();
         }
      }

      // Closes the install overlay if it is open, otherwise the mod page, otherwise the filter panel.
      // While an install runs, the first call asks to cancel it and keeps the overlay open; the next call
      // closes the overlay. Returns true when something was closed or cancelled.
      public function closeTopLayer() : Boolean
      {
         if(this.installOpen)
         {
            return this.closeInstall();
         }
         if(this.detailsOpen)
         {
            return this.closeDetails();
         }
         if(this.filterOpen)
         {
            this.closeFilters();
            return true;
         }
         return false;
      }

      // Opens the install overlay for the mod of the mod page and asks ModBrowser for its files.
      public function openInstall() : void
      {
         if(!this.detailsOpen || this.installOpen)
         {
            return;
         }
         this.installOpen = true;
         this.enterAcceptedAt = getTimer() + ENTER_IGNORE_MS;
         this.installPanel.open(this.details.modId,this.details.modName,this.installedById[this.details.modId] as Object,this.accountLoggedIn);
         this.installPanel.setGamepadMode(this.gamepadMode);
         this.installPanel.visible = true;
         this.emit(ModBrowserAction.INSTALL_OPEN,{"modId":this.details.modId});
      }

      // Esc and pad B on the overlay. A running install gets a cancel request first and the overlay stays
      // open until the plugin reports the end; a second call closes it anyway.
      public function closeInstall() : Boolean
      {
         if(!this.installOpen)
         {
            return false;
         }
         if(this.installPanel.isRunning && !this.installPanel.isCancelRequested)
         {
            this.cancelInstall();
            return true;
         }
         this.hideInstall();
         return true;
      }

      private function hideInstall() : void
      {
         this.installOpen = false;
         this.installPanel.visible = false;
         this.installPanel.reset();
      }

      private function cancelInstall() : void
      {
         this.installPanel.markCancelRequested();
         this.emit(ModBrowserAction.INSTALL_CANCEL);
      }

      // Enter, A or a click on the selected row of the overlay: install the file, or uninstall the mod. In the progress view of a finished install it goes back to the file list.
      private function activateInstallRow() : void
      {
         if(!this.installOpen || this.installPanel.isRunning)
         {
            return;
         }
         if(this.installPanel.showsProgress)
         {
            this.installPanel.showFiles();
            return;
         }
         var row:Object = this.installPanel.selectedRow;
         if(row == null)
         {
            return;
         }
         var modId:int = this.installPanel.modId;
         if(row.kind == InstallPanel.KIND_FILE)
         {
            this.installPanel.beginProgress("download");
            this.emit(ModBrowserAction.INSTALL_FILE,{"modId":modId,"fileId":row.fileId});
         }
         else if(row.kind == InstallPanel.KIND_UNINSTALL)
         {
            this.emit(ModBrowserAction.INSTALL_UNINSTALL,{"modId":modId});
            this.hideInstall();
            this.actionErrorUntil = getTimer() + ACTION_ERROR_MS;
            this.details.setNoticeKey("install_uninstall_notice",WitcherTheme.TEXT_NORMAL);
         }
      }

      private function runInstallHint(id:String) : void
      {
         if(id == InstallPanel.HINT_ACTIVATE)
         {
            this.activateInstallRow();
         }
         else if(id == InstallPanel.HINT_FILES)
         {
            this.installPanel.showFiles();
         }
         else if(id == InstallPanel.HINT_CANCEL)
         {
            if(this.installPanel.isRunning && !this.installPanel.isCancelRequested)
            {
               this.cancelInstall();
            }
         }
         else if(id == InstallPanel.HINT_CLOSE)
         {
            this.closeInstall();
         }
      }

      // Closes the mod page. Returns true when it was open.
      public function closeDetails() : Boolean
      {
         if(!this.detailsOpen)
         {
            return false;
         }
         var closedModId:int = this.details.modId;
         if(this.installOpen)
         {
            if(this.installPanel.isRunning)
            {
               this.emit(ModBrowserAction.INSTALL_CANCEL);
            }
            this.hideInstall();
         }
         this.detailsOpen = false;
         this.detailsMod = null;
         this.details.visible = false;
         this.details.clearImages();
         this.gridArea.visible = true;
         this.removeEscapeListenersIfIdle();
         this.layoutFooter();
         this.emit(ModBrowserAction.DETAILS_CLOSE,{"modId":closedModId});
         return true;
      }

      // The plugin's answer for the open mod page.
      public function setDetails(info:Object) : void
      {
         if(this.detailsOpen)
         {
            this.details.setDetails(info);
         }
      }

      // The plugin has no requestDetails: the mod page shows the summary of the list.
      public function setDetailsUnavailable() : void
      {
         if(this.detailsOpen)
         {
            this.details.setUnavailable();
         }
      }

      // Selects the next (1) or previous (-1) gallery picture of the open mod page.
      public function moveGallery(step:int) : void
      {
         if(this.detailsOpen)
         {
            this.details.moveGallery(step);
         }
      }

      // Redraws the card and the mod page of the mod when its thumbnail was stored.
      public function onThumbnailChanged(modId:int) : void
      {
         var image:Object = this.thumbnails != null ? this.thumbnails.getImage(modId) : null;
         for each(var card:ModCard in this.cards)
         {
            if(card.visible && card.modId == modId)
            {
               card.setThumbnail(image);
            }
         }
         if(this.detailsOpen && this.details.modId == modId)
         {
            this.details.redrawImages();
         }
      }

      // Redraws the mod page when one of its pictures was stored.
      public function onDetailImageChanged(modId:int, index:int) : void
      {
         if(this.detailsOpen && this.details.modId == modId)
         {
            this.details.redrawImages();
         }
      }

      // The state of the mod page for diagnostics().
      public function describeDetails() : String
      {
         return this.detailsOpen ? this.details.describe() : "open:none";
      }

      // Finds the element under a point given in window coordinates. Returns {area, index} or null.
      // While the filter panel is open only the panel and "outside the panel" are hit; while the mod
      // page is open only its gallery strip and its endorse, track and install plates are; while the
      // install overlay is open only its rows and plates, and the rest of the panel or outside it.
      public function findItemAt(localX:Number, localY:Number) : Object
      {
         var i:int;
         if(this.detailsOpen && this.installOpen)
         {
            var overlayX:Number = localX - this.installPanel.x;
            var overlayY:Number = localY - this.installPanel.y;
            var installHint:String = this.installPanel.hintIdAt(overlayX,overlayY);
            if(installHint != "")
            {
               return {"area":AREA_INSTALL_HINT,"index":0,"action":installHint};
            }
            var installRow:int = this.installPanel.rowIndexAt(overlayX,overlayY);
            if(installRow >= 0)
            {
               return {"area":AREA_INSTALL_ROW,"index":installRow};
            }
            return {"area":this.installPanel.containsPoint(overlayX,overlayY) ? AREA_INSTALL_PANEL : AREA_INSTALL_OUTSIDE,"index":0};
         }
         if(this.detailsOpen)
         {
            var galleryIndex:int = this.details.galleryIndexAt(localX - this.details.x,localY - this.details.y);
            if(galleryIndex >= 0)
            {
               return {"area":AREA_GALLERY,"index":galleryIndex};
            }
            var hintAction:String = this.details.hintActionAt(localX - this.details.x,localY - this.details.y);
            return hintAction != "" ? {"area":AREA_HINT_ACTION,"index":0,"action":hintAction} : null;
         }
         if(this.filterOpen)
         {
            var panelX:Number = localX - this.filterPanel.x;
            if(panelX >= this.filterWidth)
            {
               return {"area":AREA_OUTSIDE_PANEL,"index":0};
            }
            if(panelX >= this.margin && panelX < this.filterWidth - this.margin && localY >= this.listTop && localY < this.listTop + this.visibleCategories * this.categoryItemHeight)
            {
               i = this.categoryTop + int((localY - this.listTop) / this.categoryItemHeight);
               if(i < this.categories.length)
               {
                  return {"area":AREA_CATEGORY,"index":i};
               }
            }
            return {"area":AREA_FILTER_PANEL,"index":0};
         }
         if(this.filtersRect.contains(localX,localY))
         {
            return {"area":AREA_FILTER_BUTTON,"index":0};
         }
         if(this.installedRect.contains(localX,localY))
         {
            return {"area":AREA_INSTALLED,"index":0};
         }
         if(this.loginAvailable && this.accountRect.contains(localX,localY))
         {
            return {"area":AREA_ACCOUNT,"index":0};
         }
         for(i = 0; i < this.sortRects.length; i++)
         {
            if((this.sortRects[i] as Rectangle).contains(localX,localY))
            {
               return {"area":AREA_SORT,"index":i};
            }
         }
         if(this.pagerPreviousRect.contains(localX,localY))
         {
            return {"area":AREA_PAGER,"index":-1};
         }
         if(this.pagerNextRect.contains(localX,localY))
         {
            return {"area":AREA_PAGER,"index":1};
         }
         var offsetX:Number = localX - this.gridX;
         var offsetY:Number = localY - this.gridY;
         if(offsetX < 0 || offsetY < 0)
         {
            return null;
         }
         var column:int = int(offsetX / (this.cardWidth + this.cardGap));
         var row:int = int(offsetY / (this.cardHeight + this.cardGap));
         if(column >= GRID_COLUMNS || row >= GRID_ROWS || offsetX - column * (this.cardWidth + this.cardGap) > this.cardWidth || offsetY - row * (this.cardHeight + this.cardGap) > this.cardHeight)
         {
            return null;
         }
         i = row * GRID_COLUMNS + column;
         return i < this.mods.length ? {"area":AREA_CARD,"index":i} : null;
      }

      // The image of a mod page picture, or for index -1 the thumbnail of the list. Used by ModDetails.
      private function lookupImage(modId:int, index:int) : Object
      {
         if(this.thumbnails == null)
         {
            return null;
         }
         return index < 0 ? this.thumbnails.getImage(modId) : this.thumbnails.getDetailImage(modId,index);
      }

      private function requestViewerAction(action:String) : void
      {
         if(!this.detailsOpen || !this.accountLoggedIn)
         {
            return;
         }
         this.emit(action,{"modId":this.details.modId,"version":this.details.versionText});
      }

      // Pushes the viewer flags to the cards and to the open mod page.
      private function updateViewerState() : void
      {
         for each(var card:ModCard in this.cards)
         {
            if(card.visible)
            {
               card.setViewerFlags(this.endorsedIds[card.modId] === true,this.trackedIds[card.modId] === true);
            }
         }
         this.updateDetailsViewer();
      }

      private function updateDetailsViewer() : void
      {
         if(!this.detailsOpen)
         {
            return;
         }
         var modId:int = this.details.modId;
         this.details.setViewer(this.accountKnown,this.accountLoggedIn,this.endorsedIds[modId] === true,this.trackedIds[modId] === true,this.pendingModId == modId ? this.pendingAction : "");
      }

      // The label of the Install plate: Install, Update when Nexus has a newer file, Reinstall/Uninstall.
      // It is passed as a text key.
      private function updateDetailsInstall() : void
      {
         if(!this.detailsOpen)
         {
            return;
         }
         var entry:Object = this.installedById[this.details.modId] as Object;
         if(entry == null)
         {
            this.details.setInstallLabel("hint_install");
         }
         else
         {
            this.details.setInstallLabel(entry.updateAvailable === true ? "hint_update" : "hint_reinstall_uninstall");
         }
      }

      // The text key of the label on the thumbnail of a card: card_removed, card_update, card_installed or "".
      private function installBadge(modId:int) : String
      {
         if(this.removedIds[modId] === true)
         {
            return "card_removed";
         }
         var entry:Object = this.installedById[modId] as Object;
         if(entry == null)
         {
            return "";
         }
         return entry.updateAvailable === true ? "card_update" : "card_installed";
      }

      private function emit(action:String, item:Object = null) : void
      {
         if(this.actionHandler != null)
         {
            this.actionHandler(action,item);
         }
      }

      private function onAddedToStage(event:Event) : void
      {
         if(this.listenedStage == null && this.stage != null)
         {
            this.listenedStage = this.stage;
            this.listenedStage.addEventListener(Event.RESIZE,this.onStageResize);
         }
      }

      private function onRemovedFromStage(event:Event) : void
      {
         this.swallowEscapeUp = false;
         this.removeEscapeListeners();
         if(this.listenedStage != null)
         {
            this.listenedStage.removeEventListener(Event.RESIZE,this.onStageResize);
            this.listenedStage = null;
         }
      }

      private function onStageResize(event:Event) : void
      {
         if(this.visible)
         {
            this.placeInStage();
         }
      }

      private function onFadeFrame(event:Event) : void
      {
         var progress:Number = (getTimer() - this.fadeStartedAt) / FADE_IN_MS;
         if(progress >= 1)
         {
            this.alpha = 1;
            this.fading = false;
            this.removeEventListener(Event.ENTER_FRAME,this.onFadeFrame);
            return;
         }
         this.alpha = Math.max(0,progress);
      }

      // Alpha of the selection frames: 1.0 at the start of each period, PULSE_MIN_ALPHA in the middle.
      // The listener removes itself on the first frame after the window is hidden; markOpened adds it again.
      private function onPulseFrame(event:Event) : void
      {
         if(!this.visible)
         {
            this.pulsing = false;
            this.removeEventListener(Event.ENTER_FRAME,this.onPulseFrame);
            return;
         }
         var phase:Number = (getTimer() % PULSE_PERIOD_MS) / PULSE_PERIOD_MS * Math.PI * 2;
         var pulseAlpha:Number = (1 + PULSE_MIN_ALPHA) / 2 + (1 - PULSE_MIN_ALPHA) / 2 * Math.cos(phase);
         this.gridFrame.alpha = pulseAlpha;
         this.filterFrame.alpha = pulseAlpha;
         this.details.setPulseAlpha(pulseAlpha);
         this.installPanel.setPulseAlpha(pulseAlpha);
         if(this.actionErrorUntil > 0 && getTimer() >= this.actionErrorUntil)
         {
            this.actionErrorUntil = 0;
            this.details.setActionError("");
         }
      }

      private function onSlideFrame(event:Event) : void
      {
         var progress:Number = (getTimer() - this.slideStartedAt) / SLIDE_MS;
         if(progress >= 1)
         {
            this.slide = this.slideTo;
            this.sliding = false;
            this.removeEventListener(Event.ENTER_FRAME,this.onSlideFrame);
         }
         else
         {
            var eased:Number = 1 - (1 - progress) * (1 - progress);
            this.slide = this.slideFrom + (this.slideTo - this.slideFrom) * eased;
         }
         this.placeFilterPanel();
      }

      // Moves the filter panel toward target (1 in, 0 out) over SLIDE_MS.
      private function startSlide(target:Number) : void
      {
         this.slideFrom = this.slide;
         this.slideTo = target;
         this.slideStartedAt = getTimer();
         if(!this.sliding)
         {
            this.sliding = true;
            this.addEventListener(Event.ENTER_FRAME,this.onSlideFrame);
         }
      }

      private function placeFilterPanel() : void
      {
         this.filterPanel.visible = this.slide > 0;
         this.filterPanel.x = Math.round((this.slide - 1) * (this.filterWidth + FILTER_SHADOW_WIDTH));
      }

      // Esc is caught on the stage for as long as the window is open. With the mod page or the filter
      // panel open it closes that layer; on the grid it asks ModBrowser to close the window. In the game
      // the main menu did not close the window on Esc by itself, and stopping the event keeps the game's
      // Cancel (sent on key release) from backing out of the main menu after the window has closed.
      // Both phases are listened to because the event target can be the stage itself.
      private function addEscapeListeners() : void
      {
         if(this.listenedStage == null)
         {
            return;
         }
         this.listenedStage.addEventListener(KeyboardEvent.KEY_DOWN,this.onStageKeyDown,true,int.MAX_VALUE);
         this.listenedStage.addEventListener(KeyboardEvent.KEY_DOWN,this.onStageKeyDown,false,int.MAX_VALUE);
         this.listenedStage.addEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,true,int.MAX_VALUE);
         this.listenedStage.addEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,false,int.MAX_VALUE);
      }

      private function removeEscapeListeners() : void
      {
         if(this.listenedStage == null)
         {
            return;
         }
         this.listenedStage.removeEventListener(KeyboardEvent.KEY_DOWN,this.onStageKeyDown,true);
         this.listenedStage.removeEventListener(KeyboardEvent.KEY_DOWN,this.onStageKeyDown,false);
         // The key-up listeners stay until the Esc release has been swallowed.
         if(!this.swallowEscapeUp)
         {
            this.listenedStage.removeEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,true);
            this.listenedStage.removeEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,false);
         }
      }

      private function removeEscapeListenersIfIdle() : void
      {
         if(!this.visible)
         {
            this.removeEscapeListeners();
         }
      }

      // Called by ModBrowser when the window has closed. The key-up listeners stay until a swallowed Esc
      // release has arrived.
      public function releaseEscape() : void
      {
         this.removeEscapeListeners();
      }

      private function onStageKeyDown(event:KeyboardEvent) : void
      {
         this.noteKey(event.keyCode);
         if(event.keyCode != Keyboard.ESCAPE || !this.visible)
         {
            return;
         }
         event.stopImmediatePropagation();
         if(this.swallowEscapeUp)
         {
            // Key auto-repeat of a held Esc: the press already acted.
            return;
         }
         this.swallowEscapeUp = true;
         var layer:String = this.topLayerName;
         if(this.closeTopLayer())
         {
            this.noteEscapeClosedLayer(layer);
         }
         else
         {
            this.lastEscapeEventAt = getTimer();
            this.traceEscape("esc down: close window");
            this.emit(ModBrowserAction.CLOSE);
         }
      }

      private function onStageKeyUp(event:KeyboardEvent) : void
      {
         if(event.keyCode != Keyboard.ESCAPE || !this.swallowEscapeUp)
         {
            return;
         }
         event.stopImmediatePropagation();
         this.swallowEscapeUp = false;
         this.lastEscapeEventAt = getTimer();
         this.traceEscape("esc up");
         if(!this.visible && this.listenedStage != null)
         {
            this.listenedStage.removeEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,true);
            this.listenedStage.removeEventListener(KeyboardEvent.KEY_UP,this.onStageKeyUp,false);
         }
      }

      // The key codes of the last 5 KEY_DOWN events that reached the window, oldest first, for diagnostics().
      public function describeKeys() : String
      {
         return this.recentKeys.length > 0 ? this.recentKeys.join(",") : "none";
      }

      private function noteKey(keyCode:uint) : void
      {
         this.recentKeys.push(keyCode);
         if(this.recentKeys.length > 5)
         {
            this.recentKeys.shift();
         }
      }

      // The window has stage focus while it is the active component. Gamepad D-pad, stick and A are
      // expected to arrive as these key events. Tab is not used: the game maps it to Back.
      private function onKeyDown(event:KeyboardEvent) : void
      {
         this.noteKey(event.keyCode);
         if(this.detailsOpen)
         {
            this.onDetailsKeyDown(event);
            return;
         }
         if(this.filterOpen)
         {
            this.onFilterKeyDown(event);
            return;
         }
         switch(event.keyCode)
         {
            case Keyboard.UP:
               this.moveSelection(0,-1);
               break;
            case Keyboard.DOWN:
               this.moveSelection(0,1);
               break;
            case Keyboard.LEFT:
               this.moveSelection(-1,0);
               break;
            case Keyboard.RIGHT:
               this.moveSelection(1,0);
               break;
            case Keyboard.ENTER:
               if(getTimer() >= this.enterAcceptedAt)
               {
                  this.openDetails();
               }
               break;
            case KEY_F:
               this.openFilters();
               break;
            case KEY_L:
               this.emit(ModBrowserAction.INSTALLED_TOGGLE);
               break;
            case KEY_N:
               if(this.loginAvailable)
               {
                  this.emit(ModBrowserAction.LOGIN_TOGGLE);
               }
               break;
            case Keyboard.PAGE_UP:
               this.emit(ModBrowserAction.PAGE_PREVIOUS);
               break;
            case Keyboard.PAGE_DOWN:
               this.emit(ModBrowserAction.PAGE_NEXT);
               break;
            case KEY_Q:
               this.emit(ModBrowserAction.SORT_PREVIOUS);
               break;
            case KEY_E:
               this.emit(ModBrowserAction.SORT_NEXT);
               break;
         }
      }

      private function onFilterKeyDown(event:KeyboardEvent) : void
      {
         switch(event.keyCode)
         {
            case Keyboard.UP:
               this.moveCategoryCursor(-1);
               break;
            case Keyboard.DOWN:
               this.moveCategoryCursor(1);
               break;
            case Keyboard.ENTER:
               if(getTimer() >= this.enterAcceptedAt)
               {
                  this.applyCategory();
               }
               break;
            case Keyboard.RIGHT:
            case KEY_F:
               this.closeFilters();
               break;
            case Keyboard.ESCAPE:
               event.stopImmediatePropagation();
               this.swallowEscapeUp = true;
               this.closeFilters();
               this.noteEscapeClosedLayer("filters");
               break;
         }
      }

      private function onInstallKeyDown(event:KeyboardEvent) : void
      {
         switch(event.keyCode)
         {
            case Keyboard.ESCAPE:
               event.stopImmediatePropagation();
               this.swallowEscapeUp = true;
               this.closeInstall();
               this.noteEscapeClosedLayer("install");
               break;
            case Keyboard.UP:
               this.installPanel.moveSelection(-1);
               break;
            case Keyboard.DOWN:
               this.installPanel.moveSelection(1);
               break;
            case Keyboard.ENTER:
               if(getTimer() >= this.enterAcceptedAt)
               {
                  this.activateInstallRow();
               }
               break;
            case KEY_C:
               if(this.installPanel.isRunning && !this.installPanel.isCancelRequested)
               {
                  this.cancelInstall();
               }
               break;
         }
      }

      private function onDetailsKeyDown(event:KeyboardEvent) : void
      {
         if(this.installOpen)
         {
            this.onInstallKeyDown(event);
            return;
         }
         switch(event.keyCode)
         {
            case Keyboard.ENTER:
               if(getTimer() >= this.enterAcceptedAt)
               {
                  this.openInstall();
               }
               break;
            case KEY_I:
               this.openInstall();
               break;
            case Keyboard.ESCAPE:
               event.stopImmediatePropagation();
               this.swallowEscapeUp = true;
               this.closeDetails();
               this.noteEscapeClosedLayer("details");
               break;
            case Keyboard.UP:
               this.details.scrollDescription(-this.details.scrollStep);
               break;
            case Keyboard.DOWN:
               this.details.scrollDescription(this.details.scrollStep);
               break;
            case Keyboard.PAGE_UP:
               this.details.scrollDescriptionPage(-1);
               break;
            case Keyboard.PAGE_DOWN:
               this.details.scrollDescriptionPage(1);
               break;
            case Keyboard.LEFT:
               this.details.moveGallery(-1);
               break;
            case Keyboard.RIGHT:
               this.details.moveGallery(1);
               break;
            case KEY_V:
               this.toggleEndorsement();
               break;
            case KEY_T:
               this.toggleTracking();
               break;
         }
      }

      private function onMouseClick(event:MouseEvent) : void
      {
         var item:Object = this.findItemAt(event.localX,event.localY);
         if(item == null)
         {
            return;
         }
         if(item.area == AREA_CARD)
         {
            this.setSelectedIndex(int(item.index));
            this.openDetails();
         }
         else if(item.area == AREA_CATEGORY)
         {
            this.categoryCursor = int(item.index);
            this.applyCategory();
         }
         else if(item.area == AREA_OUTSIDE_PANEL)
         {
            this.closeFilters();
         }
         else if(item.area == AREA_FILTER_BUTTON)
         {
            this.openFilters();
         }
         else if(item.area == AREA_SORT)
         {
            this.emit(ModBrowserAction.SORT_SET,item);
         }
         else if(item.area == AREA_PAGER)
         {
            this.emit(int(item.index) < 0 ? ModBrowserAction.PAGE_PREVIOUS : ModBrowserAction.PAGE_NEXT);
         }
         else if(item.area == AREA_GALLERY)
         {
            this.details.selectImage(int(item.index));
         }
         else if(item.area == AREA_INSTALLED)
         {
            this.emit(ModBrowserAction.INSTALLED_TOGGLE);
         }
         else if(item.area == AREA_ACCOUNT)
         {
            this.emit(ModBrowserAction.LOGIN_TOGGLE);
         }
         else if(item.area == AREA_INSTALL_ROW)
         {
            this.installPanel.selectRow(int(item.index));
            this.activateInstallRow();
         }
         else if(item.area == AREA_INSTALL_HINT)
         {
            this.runInstallHint(String(item.action));
         }
         else if(item.area == AREA_INSTALL_OUTSIDE)
         {
            if(!this.installPanel.isRunning)
            {
               this.closeInstall();
            }
         }
         else if(item.area == AREA_HINT_ACTION)
         {
            if(item.action == ModDetails.HINT_INSTALL)
            {
               this.openInstall();
            }
            else if(item.action == ModDetails.HINT_ENDORSE)
            {
               this.toggleEndorsement();
            }
            else
            {
               this.toggleTracking();
            }
         }
      }

      // event.delta is positive when the wheel moves away from the user. On the mod page the wheel
      // scrolls the description, over the filter panel it moves the category cursor, elsewhere it changes the page.
      private function onMouseWheel(event:MouseEvent) : void
      {
         if(event.delta == 0)
         {
            return;
         }
         var direction:int = event.delta > 0 ? -1 : 1;
         if(this.installOpen)
         {
            this.installPanel.moveSelection(direction);
         }
         else if(this.detailsOpen)
         {
            this.details.scrollDescription(direction * this.details.scrollStep * 1.5);
         }
         else if(this.filterOpen)
         {
            if(event.localX - this.filterPanel.x < this.filterWidth)
            {
               this.moveCategoryCursor(direction);
            }
         }
         else
         {
            this.emit(direction < 0 ? ModBrowserAction.PAGE_PREVIOUS : ModBrowserAction.PAGE_NEXT);
         }
      }

      // Hovering a card selects it. Hovering a category only draws a faint tint; a click applies it.
      private function onMouseMove(event:MouseEvent) : void
      {
         if(this.detailsOpen)
         {
            if(this.installOpen)
            {
               var overlayItem:Object = this.findItemAt(event.localX,event.localY);
               if(overlayItem != null && overlayItem.area == AREA_INSTALL_ROW)
               {
                  this.installPanel.selectRow(int(overlayItem.index));
               }
            }
            return;
         }
         var item:Object = this.findItemAt(event.localX,event.localY);
         var hovered:int = item != null && item.area == AREA_CATEGORY ? int(item.index) : -1;
         if(hovered != this.hoverCategory)
         {
            this.hoverCategory = hovered;
            this.updateCategories();
         }
         if(item != null && item.area == AREA_CARD && int(item.index) != this.selectedIndex)
         {
            this.setSelectedIndex(int(item.index));
         }
      }

      private function onMouseLeave(event:MouseEvent) : void
      {
         if(this.hoverCategory >= 0)
         {
            this.hoverCategory = -1;
            this.updateCategories();
         }
      }

      private function moveSelection(columnStep:int, rowStep:int) : void
      {
         var column:int = this.selectedIndex % GRID_COLUMNS;
         var row:int = int(this.selectedIndex / GRID_COLUMNS);
         this.pageEdgeRow = -1;
         this.pageEdgeColumn = -1;
         // Left on the first column goes to the previous page, or opens the filter panel on the first page.
         // Right on the last card of a row goes to the next page.
         if(columnStep < 0 && column == 0)
         {
            if(this.pageIndexValue > 0)
            {
               this.pageEdgeRow = row;
               this.pageEdgeColumn = GRID_COLUMNS - 1;
               this.emit(ModBrowserAction.PAGE_PREVIOUS);
            }
            else
            {
               this.openFilters();
            }
            return;
         }
         if(columnStep > 0 && (column == GRID_COLUMNS - 1 || this.selectedIndex >= this.mods.length - 1))
         {
            if(this.pageIndexValue + 1 < this.pageCountValue)
            {
               this.pageEdgeRow = row;
               this.pageEdgeColumn = 0;
               this.emit(ModBrowserAction.PAGE_NEXT);
            }
            return;
         }
         var newColumn:int = Math.max(0,Math.min(GRID_COLUMNS - 1,column + columnStep));
         var rowCount:int = int((this.mods.length + GRID_COLUMNS - 1) / GRID_COLUMNS);
         var newRow:int = Math.max(0,Math.min(rowCount - 1,row + rowStep));
         var target:int = newRow * GRID_COLUMNS + newColumn;
         if(target >= this.mods.length)
         {
            // Moving down into a short last row lands on its last card; moving right past it stays.
            if(rowStep == 0)
            {
               return;
            }
            target = this.mods.length - 1;
         }
         this.setSelectedIndex(target);
      }

      private function moveCategoryCursor(step:int) : void
      {
         if(this.categories.length == 0)
         {
            return;
         }
         this.categoryCursor = Math.max(0,Math.min(this.categories.length - 1,this.categoryCursor + step));
         this.scrollCategoryIntoView();
         this.updateCategories();
      }

      private function openFilters() : void
      {
         if(this.filterOpen || this.detailsOpen)
         {
            return;
         }
         this.filterOpen = true;
         this.categoryCursor = this.appliedCategory;
         this.hoverCategory = -1;
         this.scrollCategoryIntoView();
         this.startSlide(1);
         this.addEscapeListeners();
         this.updateCategories();
         this.updateSelection();
         this.layoutFooter();
      }

      // Closes the panel without applying the category under the cursor.
      private function closeFilters() : void
      {
         if(!this.filterOpen)
         {
            return;
         }
         this.filterOpen = false;
         this.categoryCursor = this.appliedCategory;
         this.hoverCategory = -1;
         this.startSlide(0);
         this.removeEscapeListenersIfIdle();
         this.updateCategories();
         this.updateSelection();
         this.layoutFooter();
      }

      private function applyCategory() : void
      {
         if(this.categories.length == 0)
         {
            return;
         }
         this.appliedCategory = this.categoryCursor;
         this.closeFilters();
         this.emit(ModBrowserAction.CATEGORY_APPLY,{"index":this.appliedCategory});
      }

      private function openDetails() : void
      {
         var mod:Object = this.selectedMod;
         if(mod == null || this.detailsOpen || this.filterOpen)
         {
            return;
         }
         this.details.setMod(mod);
         this.details.setGamepadMode(this.gamepadMode);
         this.detailsMod = mod;
         this.detailsOpen = true;
         this.actionErrorUntil = 0;
         this.updateDetailsViewer();
         this.updateDetailsInstall();
         this.enterAcceptedAt = getTimer() + ENTER_IGNORE_MS;
         this.details.visible = true;
         this.gridArea.visible = false;
         this.addEscapeListeners();
         this.layoutFooter();
         this.emit(ModBrowserAction.DETAILS_OPEN,{"modId":this.details.modId});
      }

      private function setSelectedIndex(index:int) : void
      {
         this.selectedIndex = index;
         this.updateSelection();
      }

      // Creates every display object that is not part of a pool, then lays them out for the fallback
      // stage size. placeInStage lays them out again for the real stage.
      private function createWindowRoot() : void
      {
         this.dimLayer = this.createLayer(this,"mod_browser_dim");
         this.backgroundGraphics = this.createLayer(this,"mod_browser_background");
         // These two layers are what the mouse hits; the window (mouseChildren off) is the event target.
         this.dimLayer.mouseEnabled = true;
         this.backgroundGraphics.mouseEnabled = true;
         this.gridArea = this.createLayer(this,"grid_area");
         this.topBarGraphics = this.createLayer(this.gridArea,"top_bar");
         this.filtersField = ModText.createField(this.gridArea,"show_filters",Texts.get("top_show_filters"),WitcherTheme.PLATE_TEXT,"center");
         this.countField = ModText.createField(this.gridArea,"found"," ",WitcherTheme.FOUND_TEXT);
         this.accountField = ModText.createField(this.gridArea,"account"," ",WitcherTheme.TEXT_NORMAL,"right");
         for(var i:int = 0; i < SORT_TEXT_KEYS.length; i++)
         {
            this.sortFields.push(ModText.createField(this.gridArea,"sort_" + i,Texts.get(String(SORT_TEXT_KEYS[i])),WitcherTheme.PLATE_TEXT,"center"));
         }
         this.installedField = ModText.createField(this.gridArea,"installed_plate",Texts.get("top_installed"),WitcherTheme.PLATE_TEXT,"center");
         this.cardLayer = this.createLayer(this.gridArea,"cards");
         for(var j:int = 0; j < GRID_CARDS; j++)
         {
            var card:ModCard = new ModCard();
            card.visible = false;
            this.cardLayer.addChild(card);
            this.cards.push(card);
         }
         this.gridFrame = this.createLayer(this.gridArea,"grid_selection");
         this.pagerGraphics = this.createLayer(this.gridArea,"pager");
         this.pagerField = ModText.createField(this.gridArea,"pager_text"," ",WitcherTheme.TEXT_TAN,"center");
         this.emptyField = ModText.createField(this.gridArea,"empty"," ",WitcherTheme.TEXT_NORMAL,"center");
         this.details = new ModDetails();
         this.details.imageLookup = this.lookupImage;
         this.addChild(this.details);
         this.installPanel = new InstallPanel();
         this.addChild(this.installPanel);
         this.footerHints = new HintRow();
         this.footerHints.padGlyphs = this.gamepadMode;
         this.addChild(this.footerHints);
         this.statusField = ModText.createField(this,"status"," ",WitcherTheme.TEXT_NORMAL);
         this.noticeField = ModText.createField(this,"notice"," ",WitcherTheme.TEXT_NORMAL,"right");
         this.filterPanel = this.createLayer(this,"filter_panel");
         this.filterShadow = new Shape();
         this.filterPanel.addChild(this.filterShadow);
         this.filterBackground = new Shape();
         this.filterPanel.addChild(this.filterBackground);
         this.categoryGraphics = new Shape();
         this.filterPanel.addChild(this.categoryGraphics);
         this.filterTitleField = ModText.createField(this.filterPanel,"filter_title",Texts.get("filter_title"),WitcherTheme.FILTER_TITLE);
         this.filterFrame = this.createLayer(this.filterPanel,"filter_selection");
         this.filterPanel.visible = false;
         this.placeInStage();
      }

      private function createLayer(parentLayer:Sprite, layerName:String) : Sprite
      {
         var layer:Sprite = new Sprite();
         layer.name = layerName;
         layer.mouseEnabled = false;
         layer.mouseChildren = false;
         parentLayer.addChild(layer);
         return layer;
      }

      private function growCategoryPool(count:int) : void
      {
         while(this.categoryFields.length < count)
         {
            this.categoryFields.push(ModText.createField(this.filterPanel,"category_" + this.categoryFields.length," ",WitcherTheme.TEXT_NORMAL));
         }
      }

      // Lays out every static element for the given window size, then redraws the content.
      private function applyLayout(width:Number, height:Number) : void
      {
         this.panelWidth = width;
         this.panelHeight = height;
         this.unit = Math.min(width / 1920,height / 1080);
         this.margin = Math.round(20 * this.unit);
         this.backgroundGraphics.graphics.clear();
         this.backgroundGraphics.graphics.beginFill(WitcherTheme.WINDOW_BACKGROUND,WitcherTheme.WINDOW_BACKGROUND_ALPHA);
         this.backgroundGraphics.graphics.drawRect(0,0,width,height);
         this.backgroundGraphics.graphics.endFill();
         this.layoutGrid();
         this.layoutFilterPanel();
         this.layoutTopBar();
         this.updateCards();
         this.updateSelection();
         this.updatePager();
         this.updateEmptyText();
         var detailsPad:Number = Math.round(width * 0.0125);
         this.details.x = detailsPad;
         this.details.y = detailsPad;
         this.details.layout(width - detailsPad * 2,height - detailsPad * 2);
         this.installPanel.x = detailsPad;
         this.installPanel.y = detailsPad;
         this.installPanel.layout(width - detailsPad * 2,height - detailsPad * 2,this.details.layoutScale);
         this.layoutFooter();
      }

      // The filter panel: black, a soft shadow on its right edge, the title and the category list.
      private function layoutFilterPanel() : void
      {
         this.filterWidth = Math.min(Math.round(this.panelWidth * 0.6),Math.round(FILTER_DESIGN_WIDTH * this.unit));
         var g:* = this.filterBackground.graphics;
         g.clear();
         g.beginFill(WitcherTheme.FILTER_BACKGROUND,1);
         g.drawRect(0,0,this.filterWidth,this.panelHeight);
         g.endFill();
         g.beginFill(WitcherTheme.BORDER,0.8);
         g.drawRect(this.filterWidth - 1,0,1,this.panelHeight);
         g.endFill();
         var shadow:* = this.filterShadow.graphics;
         shadow.clear();
         var box:Matrix = new Matrix();
         box.createGradientBox(FILTER_SHADOW_WIDTH,this.panelHeight,0,this.filterWidth,0);
         shadow.beginGradientFill(GradientType.LINEAR,[0,0],[0.7,0],[0,255],box);
         shadow.drawRect(this.filterWidth,0,FILTER_SHADOW_WIDTH,this.panelHeight);
         shadow.endFill();
         var titleSize:Number = Math.max(12,Math.round(30 * this.unit));
         var titleHeight:Number = ModText.lineHeight(titleSize);
         var titleY:Number = Math.round(24 * this.unit);
         ModText.setSize(this.filterTitleField,titleSize,WitcherTheme.FILTER_TITLE,1);
         ModText.place(this.filterTitleField,this.margin - 2,titleY,this.filterWidth - this.margin * 2,titleHeight);
         var underlineY:Number = titleY + titleHeight + Math.round(4 * this.unit);
         g.beginFill(WitcherTheme.BORDER,0.8);
         g.drawRect(this.margin,underlineY,this.filterWidth - this.margin * 2,2);
         g.endFill();
         this.listTop = underlineY + Math.round(18 * this.unit);
         this.categoryItemHeight = Math.round(44 * this.unit);
         this.visibleCategories = Math.max(1,int((this.panelHeight - this.listTop - this.margin) / this.categoryItemHeight));
         this.growCategoryPool(this.visibleCategories);
         var textSize:Number = Math.max(11,Math.round(24 * this.unit));
         for(var i:int = 0; i < this.categoryFields.length; i++)
         {
            var field:TextField = this.categoryFields[i] as TextField;
            ModText.setSize(field,textSize,WitcherTheme.TEXT_NORMAL);
            ModText.place(field,this.margin + Math.round(10 * this.unit) - 2,this.listTop + i * this.categoryItemHeight + (this.categoryItemHeight - ModText.lineHeight(textSize)) / 2,this.filterWidth - this.margin * 2 - Math.round(24 * this.unit),ModText.lineHeight(textSize));
         }
         this.scrollCategoryIntoView();
         this.updateCategories();
         this.placeFilterPanel();
      }

      // Card size and the vertical positions of the list page. The scale is the one at which the
      // Witcher 3 layout (grid 1539 wide) fits the window width and its rows fit the height.
      private function layoutGrid() : void
      {
         var designGridHeight:Number = GRID_ROWS * ModCard.DESIGN_HEIGHT + (GRID_ROWS - 1) * DESIGN_CARD_GAP;
         var designHeight:Number = DESIGN_TOP_MARGIN + DESIGN_PLATE_HEIGHT + DESIGN_BAR_GAP + designGridHeight + DESIGN_PAGER_GAP + DESIGN_PAGER_HEIGHT + DESIGN_FOOTER_GAP + DESIGN_FOOTER_HEIGHT + DESIGN_BOTTOM_MARGIN;
         var sc:Number = Math.min((this.panelWidth - MIN_SIDE_MARGIN * 2) / DESIGN_GRID_WIDTH,this.panelHeight / designHeight);
         this.listScale = sc;
         this.cardGap = Math.round(DESIGN_CARD_GAP * sc);
         this.cardWidth = Math.floor(ModCard.DESIGN_WIDTH * sc);
         this.cardHeight = Math.round(this.cardWidth * ModCard.DESIGN_HEIGHT / ModCard.DESIGN_WIDTH);
         this.gridWidth = GRID_COLUMNS * this.cardWidth + (GRID_COLUMNS - 1) * this.cardGap;
         var gridHeight:Number = GRID_ROWS * this.cardHeight + (GRID_ROWS - 1) * this.cardGap;
         var rest:Number = (designHeight - designGridHeight) * sc;
         var top:Number = Math.max(0,Math.round((this.panelHeight - gridHeight - rest) / 2));
         this.plateHeight = Math.round(DESIGN_PLATE_HEIGHT * sc);
         this.barY = top + Math.round(DESIGN_TOP_MARGIN * sc);
         this.gridX = Math.round((this.panelWidth - this.gridWidth) / 2);
         this.gridY = this.barY + this.plateHeight + Math.round(DESIGN_BAR_GAP * sc);
         this.pagerSize = Math.round(DESIGN_PAGER_HEIGHT * sc);
         this.pagerY = this.gridY + gridHeight + Math.round(DESIGN_PAGER_GAP * sc);
         this.footerCenterY = this.pagerY + this.pagerSize + Math.round(DESIGN_FOOTER_GAP * sc) + Math.round(DESIGN_FOOTER_HEIGHT * sc / 2);
         for(var i:int = 0; i < GRID_CARDS; i++)
         {
            var card:ModCard = this.cards[i] as ModCard;
            card.x = this.gridX + (i % GRID_COLUMNS) * (this.cardWidth + this.cardGap);
            card.y = this.gridY + int(i / GRID_COLUMNS) * (this.cardHeight + this.cardGap);
            card.layout(this.cardWidth,this.cardHeight);
         }
      }

      // "Show filters" plate and "Found N mods" on the left; the four sort plates right-aligned to the grid.
      // The account label is right-aligned in the gap between the count and the sort plates.
      private function layoutTopBar() : void
      {
         if(this.cardWidth == 0)
         {
            return;
         }
         var sc:Number = this.listScale;
         var plateSize:Number = Math.max(11,Math.round(20 * sc));
         var plateLineH:Number = ModText.lineHeight(plateSize);
         var platePad:Number = Math.round(14 * sc);
         var plateGap:Number = Math.round(8 * sc);
         var textY:Number = this.barY + (this.plateHeight - plateLineH) / 2;
         ModText.setSize(this.filtersField,plateSize,WitcherTheme.PLATE_TEXT);
         ModText.setText(this.filtersField,Texts.get("top_show_filters"),WitcherTheme.PLATE_TEXT);
         var filtersWidth:Number = Math.ceil(this.filtersField.textWidth) + platePad * 2;
         this.filtersRect = new Rectangle(this.gridX,this.barY,filtersWidth,this.plateHeight);
         ModText.place(this.filtersField,this.gridX,textY,filtersWidth,plateLineH);
         var widths:Array = [];
         var total:Number = plateGap * (SORT_TEXT_KEYS.length - 1);
         for(var i:int = 0; i < SORT_TEXT_KEYS.length; i++)
         {
            var field:TextField = this.sortFields[i] as TextField;
            ModText.setSize(field,plateSize,WitcherTheme.PLATE_TEXT);
            ModText.setText(field,Texts.get(String(SORT_TEXT_KEYS[i])),WitcherTheme.PLATE_TEXT);
            widths.push(Math.ceil(field.textWidth) + platePad * 2);
            total += Number(widths[i]);
         }
         var plateX:Number = this.gridX + this.gridWidth - total;
         this.sortRects = [];
         for(var j:int = 0; j < SORT_TEXT_KEYS.length; j++)
         {
            this.sortRects.push(new Rectangle(plateX,this.barY,Number(widths[j]),this.plateHeight));
            ModText.place(this.sortFields[j] as TextField,plateX,textY,Number(widths[j]),plateLineH);
            plateX += Number(widths[j]) + plateGap;
         }
         ModText.setSize(this.installedField,plateSize,WitcherTheme.PLATE_TEXT);
         ModText.setText(this.installedField,Texts.get("top_installed"),WitcherTheme.PLATE_TEXT);
         var installedWidth:Number = Math.ceil(this.installedField.textWidth) + platePad * 2;
         this.installedRect = new Rectangle((this.sortRects[0] as Rectangle).x - Math.round(16 * sc) - installedWidth,this.barY,installedWidth,this.plateHeight);
         ModText.place(this.installedField,this.installedRect.x,textY,installedWidth,plateLineH);
         var countSize:Number = Math.max(11,Math.round(22 * sc));
         var countLineH:Number = ModText.lineHeight(countSize);
         var countX:Number = this.filtersRect.right + Math.round(10 * sc);
         var countY:Number = this.barY + (this.plateHeight - countLineH) / 2;
         var countWidth:Number = 0;
         this.countField.visible = this.totalValue >= 0;
         if(this.countField.visible)
         {
            ModText.setSize(this.countField,countSize,WitcherTheme.FOUND_TEXT);
            ModText.setText(this.countField,Texts.get(this.foundTextKey(),ModText.formatCount(this.totalValue)),WitcherTheme.FOUND_TEXT);
            countWidth = Math.ceil(this.countField.textWidth) + 8;
            ModText.place(this.countField,countX - 2,countY,countWidth,countLineH);
         }
         var accountLeft:Number = countX + countWidth + Math.round(20 * sc);
         var accountRight:Number = this.installedRect.x - Math.round(20 * sc);
         var accountText:String = "";
         var accountColor:uint = WitcherTheme.TEXT_NORMAL;
         if(this.accountKnown)
         {
            if(this.loginPending)
            {
               accountText = Texts.get("account_login_pending");
               accountColor = WitcherTheme.FOUND_TEXT;
            }
            else if(this.accountError != "")
            {
               accountText = this.accountError;
               accountColor = WitcherTheme.ERROR;
               if(this.loginAvailable && !this.accountLoggedIn)
               {
                  accountText += " - " + Texts.get("account_log_in_key");
               }
            }
            else if(this.accountLoggedIn)
            {
               accountText = Texts.get(this.accountPremium ? "account_logged_in_premium" : "account_logged_in",this.accountName);
               accountColor = WitcherTheme.FOUND_TEXT;
               if(this.loginCanLogOut)
               {
                  accountText += " - " + Texts.get("account_log_out_key");
               }
            }
            else
            {
               accountText = Texts.get("account_not_logged_in");
               if(this.loginAvailable)
               {
                  accountText += " - " + Texts.get("account_log_in_key");
               }
            }
         }
         this.accountField.visible = accountText != "" && accountRight > accountLeft;
         this.accountRect = new Rectangle();
         if(this.accountField.visible)
         {
            var accountSize:Number = Math.max(11,Math.round(20 * sc));
            var accountLineH:Number = ModText.lineHeight(accountSize);
            ModText.setSize(this.accountField,accountSize,accountColor);
            ModText.place(this.accountField,accountLeft,this.barY + (this.plateHeight - accountLineH) / 2,accountRight - accountLeft + 2,accountLineH);
            ModText.setFittedText(this.accountField,accountText,accountColor);
            this.accountRect = new Rectangle(accountLeft,this.barY,accountRight - accountLeft,this.plateHeight);
         }
         this.updateTopBar();
      }

      // Text key of the "Found N mods" line for the current list (Nexus or installed) and count.
      private function foundTextKey() : String
      {
         if(this.installedMode)
         {
            return this.totalValue == 1 ? "top_found_installed_one" : "top_found_installed_mods";
         }
         return this.totalValue == 1 ? "top_found_one" : "top_found_mods";
      }

      // The plates behind the top bar text: "Show filters" and the sort plates, the active sort lighter.
      private function updateTopBar() : void
      {
         var g:* = this.topBarGraphics.graphics;
         g.clear();
         if(this.sortRects.length == 0)
         {
            return;
         }
         g.beginFill(WitcherTheme.PLATE_BACKGROUND,1);
         g.drawRect(this.filtersRect.x,this.filtersRect.y,this.filtersRect.width,this.filtersRect.height);
         g.endFill();
         g.beginFill(this.installedMode ? WitcherTheme.PLATE_ACTIVE_BACKGROUND : WitcherTheme.PLATE_BACKGROUND,1);
         g.drawRect(this.installedRect.x,this.installedRect.y,this.installedRect.width,this.installedRect.height);
         g.endFill();
         ModText.setText(this.installedField,Texts.get("top_installed"),this.installedMode ? WitcherTheme.PLATE_TEXT_ACTIVE : WitcherTheme.PLATE_TEXT);
         for(var i:int = 0; i < this.sortRects.length; i++)
         {
            var rect:Rectangle = this.sortRects[i] as Rectangle;
            var active:Boolean = i == this.sortIndexValue && !this.installedMode;
            g.beginFill(active ? WitcherTheme.PLATE_ACTIVE_BACKGROUND : WitcherTheme.PLATE_BACKGROUND,1);
            g.drawRect(rect.x,rect.y,rect.width,rect.height);
            g.endFill();
            ModText.setText(this.sortFields[i] as TextField,Texts.get(String(SORT_TEXT_KEYS[i])),active ? WitcherTheme.PLATE_TEXT_ACTIVE : WitcherTheme.PLATE_TEXT);
         }
      }

      private function updatePager() : void
      {
         if(this.cardWidth == 0)
         {
            return;
         }
         var sc:Number = this.listScale;
         var textWidth:Number = Math.round(120 * sc);
         var gap:Number = Math.round(8 * sc);
         var centerX:Number = this.gridX + this.gridWidth / 2;
         var textSize:Number = Math.max(11,Math.round(20 * sc));
         var lineH:Number = ModText.lineHeight(textSize);
         ModText.setSize(this.pagerField,textSize,WitcherTheme.TEXT_TAN);
         ModText.place(this.pagerField,centerX - textWidth / 2,this.pagerY + (this.pagerSize - lineH) / 2,textWidth,lineH);
         ModText.setText(this.pagerField,this.pageCountValue > 0 ? (this.pageIndexValue + 1) + " / " + this.pageCountValue : "- / -",WitcherTheme.TEXT_TAN);
         this.pagerPreviousRect = new Rectangle(centerX - textWidth / 2 - gap - this.pagerSize,this.pagerY,this.pagerSize,this.pagerSize);
         this.pagerNextRect = new Rectangle(centerX + textWidth / 2 + gap,this.pagerY,this.pagerSize,this.pagerSize);
         var g:* = this.pagerGraphics.graphics;
         g.clear();
         var hasPrevious:Boolean = this.pageIndexValue > 0;
         var hasNext:Boolean = this.pageIndexValue + 1 < this.pageCountValue;
         this.drawPagerButton(g,this.pagerPreviousRect,-1,hasPrevious);
         this.drawPagerButton(g,this.pagerNextRect,1,hasNext);
      }

      private function drawPagerButton(g:*, rect:Rectangle, direction:int, enabled:Boolean) : void
      {
         g.beginFill(WitcherTheme.PANEL,1);
         g.drawRect(rect.x,rect.y,rect.width,rect.height);
         g.endFill();
         WitcherOrnament.outline(g,rect.x,rect.y,rect.width,rect.height,WitcherTheme.BORDER,1);
         WitcherOrnament.sideArrow(g,rect.x + rect.width / 2,rect.y + rect.height / 2,rect.height * 0.36,direction,enabled ? WitcherTheme.TEXT_TAN : WitcherTheme.ROW_LINE);
      }

      private function updateEmptyText() : void
      {
         var show:Boolean = this.mods.length == 0 && this.emptyText != "";
         this.emptyField.visible = show;
         if(!show || this.cardWidth == 0)
         {
            return;
         }
         var size:Number = Math.max(12,Math.round(26 * this.listScale));
         ModText.setSize(this.emptyField,size,WitcherTheme.TEXT_NORMAL);
         ModText.setText(this.emptyField,this.emptyText,WitcherTheme.TEXT_NORMAL);
         ModText.place(this.emptyField,this.gridX,this.gridY + this.cardHeight,this.gridWidth,ModText.lineHeight(size));
      }

      private function updateCards() : void
      {
         for(var i:int = 0; i < GRID_CARDS; i++)
         {
            var card:ModCard = this.cards[i] as ModCard;
            var mod:Object = i < this.mods.length ? this.mods[i] as Object : null;
            card.setMod(mod,mod != null && this.thumbnails != null ? this.thumbnails.getImage(int(Number(mod.modId) || 0)) : null,mod != null ? this.installBadge(int(Number(mod.modId) || 0)) : "");
            if(mod != null)
            {
               card.setViewerFlags(this.endorsedIds[card.modId] === true,this.trackedIds[card.modId] === true);
            }
         }
         this.updateSelection();
      }

      // Moves the white frame to the selected card; it is hidden while the filter panel is open.
      private function updateSelection() : void
      {
         var g:* = this.gridFrame.graphics;
         g.clear();
         var card:ModCard = this.cards[this.selectedIndex] as ModCard;
         if(this.filterOpen || card == null || !card.visible)
         {
            return;
         }
         WitcherOrnament.selectionFrame(g,card.x - SELECTION_GROW,card.y - SELECTION_GROW,this.cardWidth + SELECTION_GROW * 2,this.cardHeight + SELECTION_GROW * 2,WitcherTheme.SELECTION);
      }

      private function scrollCategoryIntoView() : void
      {
         if(this.categoryCursor < this.categoryTop)
         {
            this.categoryTop = this.categoryCursor;
         }
         else if(this.categoryCursor >= this.categoryTop + this.visibleCategories)
         {
            this.categoryTop = this.categoryCursor - this.visibleCategories + 1;
         }
         this.categoryTop = Math.max(0,Math.min(Math.max(0,this.categories.length - this.visibleCategories),this.categoryTop));
      }

      // Applied category: brown tint and white text. Cursor: tint and the white frame. Hovered
      // category: a fainter tint.
      private function updateCategories() : void
      {
         var g:* = this.categoryGraphics.graphics;
         g.clear();
         var ff:* = this.filterFrame.graphics;
         ff.clear();
         var itemWidth:Number = this.filterWidth - this.margin * 2;
         for(var i:int = 0; i < this.categoryFields.length; i++)
         {
            var field:TextField = this.categoryFields[i] as TextField;
            var index:int = this.categoryTop + i;
            if(i >= this.visibleCategories || index >= this.categories.length)
            {
               field.visible = false;
               continue;
            }
            field.visible = true;
            var itemY:Number = this.listTop + i * this.categoryItemHeight;
            var isApplied:Boolean = index == this.appliedCategory;
            var isCursor:Boolean = this.filterOpen && index == this.categoryCursor;
            var tint:Number = isCursor ? 0.5 : (isApplied ? 0.35 : (index == this.hoverCategory ? 0.15 : 0));
            if(tint > 0)
            {
               g.beginFill(WitcherTheme.FILTER_TINT,tint);
               g.drawRect(this.margin,itemY,itemWidth,this.categoryItemHeight);
               g.endFill();
            }
            if(isCursor)
            {
               WitcherOrnament.selectionFrame(ff,this.margin - 2,itemY - 2,itemWidth + 4,this.categoryItemHeight + 4,WitcherTheme.SELECTION);
            }
            ModText.setFittedText(field,index == 0 ? Texts.get("filter_all") : String(this.categories[index]),isApplied || isCursor ? WitcherTheme.FILTER_SELECTED_TEXT : WitcherTheme.TEXT_NORMAL);
         }
         if(this.categories.length > this.visibleCategories)
         {
            var trackHeight:Number = this.visibleCategories * this.categoryItemHeight;
            var thumbHeight:Number = Math.max(this.categoryItemHeight,trackHeight * this.visibleCategories / this.categories.length);
            var thumbY:Number = this.listTop + (trackHeight - thumbHeight) * this.categoryTop / (this.categories.length - this.visibleCategories);
            WitcherOrnament.scrollThumb(g,this.filterWidth - this.margin / 2 - 5,this.listTop,trackHeight,thumbY,thumbHeight,Math.max(5,Math.round(8 * this.unit)));
         }
      }

      // The key text of a GRID_HINTS or FILTER_HINTS entry: translated when it is a word, as written when it
      // is a key or pad button name.
      private function hintKeyText(keyText:String) : String
      {
         return keyText.indexOf("hint_key_") == 0 ? Texts.get(keyText) : keyText;
      }

      // Footer of the list page. Left: loading, error or cache text. Right: the hint plates, or a notice
      // while a native function is missing. The mod page has its own hints.
      private function layoutFooter() : void
      {
         if(this.panelWidth == 0)
         {
            return;
         }
         var onList:Boolean = !this.detailsOpen;
         this.footerHints.visible = onList && this.nativeReady;
         this.statusField.visible = onList;
         this.noticeField.visible = onList && !this.nativeReady;
         if(!onList)
         {
            return;
         }
         var size:Number = Math.max(10,Math.round(17 * this.listScale));
         var lineH:Number = ModText.lineHeight(size);
         var rightEdge:Number = this.gridX + this.gridWidth;
         var hintsLeft:Number = rightEdge;
         if(this.nativeReady)
         {
            var list:Array = this.filterOpen ? FILTER_HINTS : GRID_HINTS;
            var keyIndex:int = this.gamepadMode ? 1 : 0;
            var entries:Array = [];
            for each(var hint:Array in list)
            {
               entries.push([this.hintKeyText(String(hint[keyIndex])),Texts.get(String(hint[2]))]);
            }
            var rowWidth:Number = this.footerHints.setHints(entries,size);
            hintsLeft = rightEdge - rowWidth;
            this.footerHints.x = hintsLeft;
            this.footerHints.y = this.footerCenterY;
         }
         else
         {
            ModText.setSize(this.noticeField,size,WitcherTheme.TEXT_NORMAL);
            ModText.setText(this.noticeField,Texts.get("status_waiting"),WitcherTheme.TEXT_NORMAL);
            ModText.place(this.noticeField,rightEdge - 400,this.footerCenterY - lineH / 2,400,lineH);
            hintsLeft = rightEdge - Math.ceil(this.noticeField.textWidth) - 6;
         }
         ModText.setSize(this.statusField,size,this.statusIsError ? WitcherTheme.ERROR : WitcherTheme.TEXT_NORMAL);
         ModText.place(this.statusField,this.gridX - 2,this.footerCenterY - lineH / 2,hintsLeft - this.gridX - this.margin,lineH);
         ModText.setFittedText(this.statusField,this.statusText != "" ? this.statusText : " ",this.statusIsError ? WitcherTheme.ERROR : WitcherTheme.TEXT_NORMAL);
      }
   }
}

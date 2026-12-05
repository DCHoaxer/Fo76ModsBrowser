package
{
   import IBCore.JSON.JSONSupport;
   import Shared.AS3.MenuComponent;
   import flash.display.BitmapData;
   import flash.display.DisplayObject;
   import flash.display.GradientType;
   import flash.display.MovieClip;
   import flash.display.Shape;
   import flash.events.Event;
   import flash.events.FocusEvent;
   import flash.geom.Matrix;
   import flash.events.TimerEvent;
   import flash.utils.ByteArray;
   import flash.utils.Timer;
   import flash.utils.getTimer;
   
   // Document class of ModBrowser.swf. The xScal plugin loads the SWF with a Loader and adds the Loader
   // to root1 (SeventySixMenu). From then on the SWF works alone:
   //  - MainMenuLink inserts the MODS entry in front of Photo Gallery in the main list and listens for MenuAccept.
   //  - Accepting MODS calls root1.changeActiveComponent(guard), then changeActiveComponent(window). The
   //    window is a game MenuComponent, so the game gives it stage focus. The game's Back
   //    (openPreviousComponent) then lands on the empty guard component, not on MainList, so a second
   //    Back or Start of the same key press cannot reach MainList's closeAll (which leaves the main menu).
   //  - The plugin calls setPage/setLoading/setCategories/setThumbnail/setDetails/setDetailImage/setAccount/
   //    setViewerState/setActionResult/setModFiles/setInstallState/setInstallProgress/show/hide/
   //    onGamepadButton/setPadConnected/setMenuEntryText/setTexts/takeTrace/diagnostics with movie.invoke and assigns
   //    the native functions below as members of this object.
   //  - Every text the window shows comes from Texts. setTexts loads the texts of the chosen language and redraws.
   // The class is dynamic and the functions are declared public vars so native code can assign them
   // (a sealed class rejects new members). root1 is sealed: nothing is added to it.
   [SWF(width="1280", height="720", backgroundColor="#202020", frameRate="30")]
   public dynamic class ModBrowser extends MovieClip
   {
      
      // Test mod rows: modId, name, author, version, summary, endorsements, downloads, updatedAt, category.
      private static const TEST_MODS:Array = [
         [287,"SFE","Keretus","0.0.116","A component required for functionality of the mod Text Chat and other mods that read Scaleform extender data. Install it once and keep it updated.",9949,651246,"2026-03-17T20:04:30Z","User Interface"],
         [1,"Fallout 76 Quick Configuration","FelisDiligens","1.4.2","Edit the game's ini files without opening a text editor.",7902,402118,"2025-11-02T09:12:00Z","Utilities"],
         [2,"Perk Loadout Manager","Keretus","2.1","Save and load perk card loadouts.",7831,388004,"2026-01-20T18:30:00Z","Gameplay"],
         [3,"Better Inventory","Dolphinkiller","3.0.1","Sorting, search and a compact item list for the Pip-Boy inventory. Works with the stash, vendors and player trading.",6120,274410,"2026-02-08T11:45:10Z","User Interface"],
         [4,"HD Weather Overhaul","SkyPainter","1.12","Replaces the cloud, fog and rain textures with higher resolution versions.",5877,512990,"2025-12-19T07:00:00Z","Visuals"],
         [5,"Quiet Generators","HumVolume","1.0","Lowers the volume of power generators and fusion cores.",4301,98442,"2025-08-30T14:20:00Z","Audio"],
         [6,"Map Marker Plus","Nomad76","2.4.0","More map marker icons and colours, and markers for dungeon entrances you have not visited yet.",4198,187003,"2026-03-01T09:55:00Z","User Interface"],
         [7,"Ultra Wide Fix","Wideboy","0.9","Fixes stretched menus and the cropped HUD on 21:9 and 32:9 monitors.",3950,305217,"2025-10-14T19:10:00Z","Utilities"],
         [8,"Stash Weight Counter","Packrat","1.1.3","Shows the total weight of the stash and the free space in the stash header.",3702,120566,"2026-01-05T16:00:00Z","Gameplay"],
         [9,"Nuka Cola Retexture","Quantum_Fan","4.2","New label textures for every Nuka-Cola bottle and can.",3544,83110,"2025-07-22T10:30:00Z","Visuals"],
         [10,"Radio Volume Slider","Dj_Appalachia","1.0.2","Adds a separate volume slider for the radio.",3310,76040,"2025-09-12T12:00:00Z","Audio"],
         [11,"Crafting Station Highlights","Workbench","2.0","Marks the crafting stations that are missing a component for your tracked recipes.",3105,91875,"2026-02-20T21:40:00Z","Gameplay"],
         [12,"Compact Chat","Keretus","0.5.4","A chat window that shrinks while nobody is typing.",2987,45300,"2026-03-10T08:15:00Z","User Interface"],
         [13,"Camp Builder Grid","BuildItBetter","1.3","Snaps camp objects to a grid.",2840,160220,"2025-11-28T17:25:00Z","Gameplay"],
         [14,"Sharper Textures Pack","TexMaster","5.0","High resolution replacements for the ground, rock and building textures.",2755,402500,"2025-06-03T13:00:00Z","Visuals"],
         [15,"Footstep Sound Fix","Earful","1.0","Fixes missing footstep sounds on metal stairs.",2533,22870,"2025-05-17T06:45:00Z","Audio"],
         [16,"Log Viewer","Utilitarian","0.3.2","Opens the game log in a window.",2410,18930,"2026-03-12T22:05:00Z","Utilities"],
         [17,"Vendor Cap Tracker","Bottlecap","1.2.1","Shows how many caps each vendor has left today and when the stock resets.",2288,64110,"2025-12-02T15:50:00Z","Gameplay"],
         [18,"A Very Long Mod Name That Does Not Fit In The List Column Of The Mod Browser Window","TheAuthorWithAnExtremelyLongUserNameForTesting","10.2.3.4567","This summary is intentionally long. It repeats the same sentence several times so the details page has to wrap it and scroll it. It repeats the same sentence several times so the details page has to wrap it and scroll it. It repeats the same sentence several times so the detail panel has to wrap it.",2105,5120,"2026-02-14T00:00:00Z","Utilities"],
         [19,"UI","Tiny","1","Short.",1998,1200,"2024-12-31T23:59:59Z","User Interface"],
         [20,"Power Armor HUD","Steelworker","2.2","Shows the condition of each power armor piece next to the compass.",1874,70440,"2026-01-30T18:00:00Z","User Interface"],
         [21,"Dark Caves","Moonlight","1.0.5","Makes caves and buildings darker.",1760,58200,"2025-10-01T01:20:00Z","Visuals"],
         [22,"Ambient Forest Sounds","Birdsong","3.1","Adds bird, insect and wind sounds to the Forest region.",1655,33410,"2025-08-08T09:00:00Z","Audio"],
         [23,"Quick Travel Menu","Fasttravel","1.0","Lists the visited fast travel points in a menu instead of the map.",1540,49800,"2026-03-05T14:35:00Z","Utilities"],
         [24,"Legendary Effect Notes","Starred","0.8","Adds the effect text to the name of legendary items.",1422,27600,"2025-12-24T20:00:00Z","Gameplay"],
         [25,"Cleaner Scorched","GlowingOne","2.0.1","Removes the green glow from the scorched.",1310,19320,"2025-09-30T11:11:00Z","Visuals"],
         [26,"Custom Crosshair","Aimer","1.4","Seven crosshair shapes and a colour option.",1204,88900,"2026-02-02T13:30:00Z","User Interface"],
         [27,"Ammo Counter","Rounds","1.0.0","Shows the ammo of all equipped weapons.",1098,15420,"2025-11-11T16:40:00Z","Gameplay"],
         [28,"Menu Click Sounds","Soundboard","1.1","Replaces the menu click sounds.",987,6240,"2025-04-19T12:00:00Z","Audio"],
         [29,"Tiny Config Editor","Keretus","0.1","Edits the xScal config file.",42,310,"2026-03-16T10:00:00Z","Utilities"]
      ];

      // A 320 x 180 picture in the form the plugin sends as "encoded": a SWF with one bitmap shape
      // (tools/make_encoded_test_swf.py). The game's Loader cannot load PNG, so this is the only
      // encoded form that can be tested.
      [Embed(source="../test_assets/encoded_test.swf",mimeType="application/octet-stream")]
      private static const EncodedTestSwf:Class;

      // Total size of the test download: 27.0 MB.
      private static const TEST_DOWNLOAD_BYTES:Number = 28311552;

      // File sizes in KB for the test mods, used in turn by modId.
      private static const TEST_FILE_SIZES:Array = [1417,46,934,512,2048,120,7000,33,1024,3500];

      // Values for the "sort" argument of requestPage, in the order of the sort plates of the window.
      public static const SORT_KEYS:Array = ["createdAt","updatedAt","downloads","endorsements"];
      
      private static const DEFAULT_PAGE_SIZE:int = 15;
      
      // Clears a request the plugin never answered, so page and sort keys work again.
      private static const REQUEST_TIMEOUT_MS:int = 15000;
      
      private static const MAIN_LIST_CHECK_FRAMES:int = 10;

      // A game Back this soon after an Esc event that already closed a layer belongs to the same press.
      private static const ESCAPE_SAME_PRESS_MS:int = 700;

      // The window closes this many frames after the Esc release, so every event of the press has passed.
      private static const CLOSE_DELAY_FRAMES:int = 2;

      // The close does not wait for an Esc release longer than this.
      private static const CLOSE_WAIT_MAX_MS:int = 1500;

      private static const TRACE_MAX_LINES:int = 50;
      
      // Set by the plugin after the SWF loads. Null until then.
      public var requestPage:Function = null;
      
      public var closeBrowser:Function = null;
      
      // Called with (modId:int, reason:String) once per modId and format for a thumbnail the SWF could not
      // show. reason starts with "encoded:" or "bgra:", then the failed stage and the error text. The
      // plugin logs the first distinct reasons and, after an "encoded:" one, sends "bgra" instead.
      public var thumbnailFailed:Function = null;

      // Called with (modId:int) when the mod page of a mod opens. The plugin answers with setDetails and
      // with setDetailImage for each picture. Null until the plugin sets it.
      public var requestDetails:Function = null;

      // Called with (modId:int, endorse:Boolean, version:String) when the user endorses a mod (endorse true)
      // or removes the endorsement (false). version is the mod version Nexus wants with the request. The
      // plugin answers with setActionResult. Null until the plugin sets it.
      public var setEndorsement:Function = null;

      // Called with (modId:int, track:Boolean). The plugin answers with setActionResult.
      public var setTracked:Function = null;

      // Called with (modId:int) when the install overlay opens. The plugin answers with setModFiles.
      public var requestModFiles:Function = null;

      // Called with (modId:int, fileId:int) to download and install a Nexus file (Premium accounts). The
      // plugin reports through setInstallProgress.
      public var installFile:Function = null;

      // Called with (modId:int) to remove the installed mod. The plugin answers with setInstallState.
      public var uninstallMod:Function = null;

      // Called with no arguments to stop the running install; the plugin reports stage "cancelled".
      public var cancelInstall:Function = null;

      // Called with (offset:int) to show the installed mods. The plugin answers with setPage.
      public var requestInstalledPage:Function = null;

      // Called with no arguments to start the Nexus browser login, cancel it, or log out. The plugin
      // answers with setAccount.
      public var toggleLogin:Function = null;
      
      private var window:ModBrowserWindow = null;
      
      private var mainMenu:MainMenuLink = null;
      
      private var root1:* = null;
      
      private var frameCount:int = 0;
      
      // True from changeActiveComponent(window) until the game hides the window.
      private var windowActivated:Boolean = false;

      // Times the window was made active again after the game's Back closed it with a layer open.
      private var reopenCount:int = 0;

      // Times the window closed from the grid (Esc, pad B).
      private var escapeCloseCount:int = 0;

      // Empty game component below the window in the component history; see the class comment.
      private var guard:MenuComponent = null;

      // Set when the game's Back made the guard active while the window was open; onEnterFrame handles it.
      private var backPending:Boolean = false;

      // True while openWindow makes the guard active itself.
      private var activatingGuard:Boolean = false;

      // True from a close request until finishClose; the window stays up until the key press is over.
      private var closePending:Boolean = false;

      private var closeRequestedAt:int = 0;

      private var closeDelayFrames:int = 0;

      // Lines for the plugin's [esc] log, taken with takeTrace().
      private var escapeTrace:Array = [];
      
      private var categoryNames:Array = [];
      
      private var activeCategoryName:String = "";
      
      private var pageReceived:Boolean = false;
      
      private var pageOffset:int = 0;
      
      private var pageSize:int = DEFAULT_PAGE_SIZE;
      
      private var totalCount:int = 0;
      
      private var cachedAgeSeconds:Number = -1;
      
      private var errorText:String = "";
      
      private var pluginLoading:Boolean = false;
      
      private var requestPending:Boolean = false;
      
      private var requestSentAt:int = 0;
      
      private var thumbnails:ThumbnailStore = new ThumbnailStore();

      // Account from setAccount. accountKnown is false until the plugin sent it.
      private var accountKnown:Boolean = false;

      private var accountLoggedIn:Boolean = false;

      private var accountPremium:Boolean = false;

      private var accountError:String = "";

      // modId -> true for the mods the account endorsed and tracks, from setViewerState and from
      // successful setActionResult calls.
      private var endorsedIds:Object = {};

      private var trackedIds:Object = {};

      // The endorse or track request that waits for setActionResult: "endorse", "abstain", "track" or
      // "untrack", "" for none. Only one runs at a time; further presses are ignored until it ends.
      private var pendingAction:String = "";

      private var pendingModId:int = -1;

      private var pendingSentAt:int = 0;

      // modId -> the installed entry of setInstallState; modId -> true for the mods waiting for removal.
      private var installedEntries:Object = {};

      private var removalIds:Object = {};

      // True while the grid lists the installed mods (requestInstalledPage); false for the Nexus list.
      private var installedMode:Boolean = false;

      // True when the page shown last came from requestInstalledPage.
      private var pageWasInstalled:Boolean = false;

      // Stage and mod of the last setInstallProgress, for diagnostics().
      private var lastInstallStage:String = "none";

      private var lastInstallModId:int = -1;

      // The last setInstallProgress object, shown again when the overlay is opened for the mod that is still installing.
      private var lastInstallInfo:Object = null;

      // True once startTestMode ran. Without root1 the window stays open and Esc does not close it.
      private var testMode:Boolean = false;

      // The mod whose pictures the store holds for the open mod page; -1 when no mod page is open.
      private var detailsModId:int = -1;

      // Name of the last button given to onGamepadButton, for diagnostics().
      private var lastGamepadButton:String = "none";

      
      private var activationError:String = "";

      // Test mode install state: modId -> installed entry, and the mods waiting for removal.
      private var testInstalled:Object = {
         287:{"fileId":1,"version":"0.0.116","archives":["SFE - Main.ba2"],"pendingRestart":true,"updateAvailable":false},
         2:{"fileId":5,"version":"2.0","archives":["PerkLoadout.ba2"],"pendingRestart":false,"updateAvailable":true}
      };

      private var testRemoval:Array = [3];

      private var testInstallTimer:Timer = null;

      private var testInstallTick:int = 0;
      
      public function ModBrowser()
      {
         super();
         this.window = new ModBrowserWindow();
         this.window.actionHandler = this.onWindowAction;
         this.window.thumbnails = this.thumbnails;
         this.thumbnails.onChanged = this.window.onThumbnailChanged;
         this.thumbnails.onDetailChanged = this.window.onDetailImageChanged;
         this.thumbnails.onFailed = this.onThumbnailFailed;
         this.window.onTrace = this.traceEscape;
         this.guard = new MenuComponent();
         // changeActiveComponent sets stage.focus to the component it activates, inside the game's Back.
         this.guard.addEventListener(FocusEvent.FOCUS_IN,this.onGuardFocused);
         this.guard.visible = false;
         this.addChild(this.guard);
         this.addChild(this.window);
         this.mainMenu = new MainMenuLink(this.openFromMainMenu);
         this.setCategories("[]");
         this.refreshAll();
         if(this.stage != null)
         {
            this.onAddedToStage(null);
         }
         else
         {
            this.addEventListener(Event.ADDED_TO_STAGE,this.onAddedToStage);
         }
      }
      
      // page: {"query":{"sort","category","offset","count"},"totalCount","mods":[...],"error","cachedAgeSeconds"}.
      // cachedAgeSeconds -1 means the data is fresh. A cached page has an empty error and cachedAgeSeconds >= 0.
      // A failure without cache has no mods and the error text.
      public function setPage(json:String) : void
      {
         var page:Object = null;
         try
         {
            page = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            this.errorText = Texts.get("error_page_unreadable",parseFailure.message);
         }
         this.requestPending = false;
         this.pluginLoading = false;
         if(page == null)
         {
            this.refreshAll();
            return;
         }
         var query:Object = page.query as Object;
         if(query == null)
         {
            query = {};
         }
         var sortIndex:int = SORT_KEYS.indexOf(String(query.sort));
         var category:String = query.category != null ? String(query.category) : "";
         var offset:int = int(Number(query.offset) || 0);
         var installedPage:Boolean = this.installedMode;
         var keepSelection:Boolean = this.pageReceived && offset == this.pageOffset && installedPage == this.pageWasInstalled && (installedPage || (sortIndex == this.window.sortIndex && category == this.activeCategoryName));
         this.pageOffset = offset;
         // The window shows at most GRID_CARDS cards, so a larger count from the plugin must not widen the paging step.
         this.pageSize = int(Number(query.count) || 0) > 0 ? Math.min(int(Number(query.count)),ModBrowserWindow.GRID_CARDS) : DEFAULT_PAGE_SIZE;
         this.totalCount = int(Number(page.totalCount) || 0);
         this.errorText = page.error != null ? String(page.error) : "";
         this.cachedAgeSeconds = page.cachedAgeSeconds != null ? Number(page.cachedAgeSeconds) : -1;
         this.pageReceived = true;
         this.pageWasInstalled = installedPage;
         // An installed page has no sort or category; the choice of the Nexus list stays.
         if(!installedPage)
         {
            if(sortIndex >= 0)
            {
               this.window.sortIndex = sortIndex;
            }
            this.activeCategoryName = category;
            this.window.setAppliedCategory(this.indexOfCategory(category));
         }
         var pageMods:Array = page.mods as Array;
         var modIds:Array = [];
         for each(var pageMod:* in pageMods)
         {
            modIds.push(int(Number(pageMod.modId) || 0));
         }
         this.thumbnails.setPageIds(modIds,this.detailsModId);
         this.window.setMods(pageMods,keepSelection);
         this.refreshAll();
      }
      
      // format "encoded": base64 of the image file. format "bgra": "W,H," plus base64 of W*H*4 bytes in
      // ARGB order. See ThumbnailStore.
      public function setThumbnail(modId:int, format:String, data:String) : void
      {
         this.thumbnails.setThumbnail(modId,format,data);
      }
      
      // json: {"modId","name","author","version","updatedAt","createdAt","fileSize","downloads",
      // "endorsements","tags":[],"blocks":[{"type":"heading"|"paragraph","text"}|{"type":"list","items":[]}],
      // "imageCount","error"}. Ignored when modId is not the mod page that is open.
      public function setDetails(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            info = {"error":Texts.get("error_details_unreadable",parseFailure.message)};
            // The text could not be decoded; the modId is read from the raw text when it is still there.
            // Without it the error goes to the mod page only while that page waits for its first answer.
            var failedModId:int = this.findModIdInText(json);
            if(this.window.isDetailsOpen && (failedModId >= 0 ? failedModId == this.window.detailsModId : !this.window.detailsLoaded))
            {
               this.window.setDetails(info);
            }
            return;
         }
         if(info == null || !this.window.isDetailsOpen || int(Number(info.modId) || 0) != this.window.detailsModId)
         {
            return;
         }
         this.window.setDetails(info);
      }
      
      // json: {"key":"text",...} with the texts of the chosen language (the keys of Texts.as). Keys that are
      // missing or empty keep the English text. Redraws every text that is already on screen, so the plugin
      // can call it again after the window has drawn.
      public function setTexts(json:String) : void
      {
         var texts:Object = null;
         try
         {
            texts = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            trace("setTexts: " + parseFailure.message);
         }
         if(texts == null)
         {
            return;
         }
         Texts.load(texts);
         this.window.refreshTexts();
         this.refreshAll();
      }
      
      // Same formats as setThumbnail. index 0 is the large picture, 1 and up are the gallery pictures.
      // Ignored when modId is not the mod page that is open.
      public function setDetailImage(modId:int, index:int, format:String, data:String) : void
      {
         if(modId != this.detailsModId)
         {
            return;
         }
         this.thumbnails.setDetailImage(modId,index,format,data);
      }
      
      // json: {"loggedIn":true,"name":"","premium":false,"error":"","loginAvailable":false,"loginPending":false,
      // "canLogOut":false}. error is shown in the top bar in place of the account label, for example when
      // Nexus rejected the API key or the login failed. The login fields are missing from older plugins.
      public function setAccount(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            info = {"loggedIn":false,"error":Texts.get("error_account_unreadable",parseFailure.message)};
         }
         if(info == null)
         {
            return;
         }
         this.accountKnown = true;
         this.accountLoggedIn = info.loggedIn === true;
         this.accountPremium = info.premium === true;
         this.accountError = info.error != null ? String(info.error) : "";
         this.window.setAccount(this.accountLoggedIn,info.name != null ? String(info.name) : "",this.accountPremium,this.accountError,info.loginAvailable === true,info.loginPending === true,info.canLogOut === true);
      }

      // json: {"endorsed":[modId,...],"tracked":[modId,...]}. Both are full sets and replace the previous ones.
      public function setViewerState(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            trace("setViewerState: " + parseFailure.message);
         }
         if(info == null)
         {
            return;
         }
         this.endorsedIds = this.makeIdSet(info.endorsed as Array);
         this.trackedIds = this.makeIdSet(info.tracked as Array);
         this.window.setViewerState(this.endorsedIds,this.trackedIds);
      }

      // json: {"modId":287,"action":"endorse"|"abstain"|"track"|"untrack","ok":true,"error":""}. Ends the
      // request that waits for it. On ok the mod is added to or removed from the endorsed or tracked set;
      // otherwise error is shown above the plates of the mod page.
      public function setActionResult(json:String) : void
      {
         var result:Object = null;
         try
         {
            result = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            // The answer has no readable modId; the error is for the mod page of the request that waited.
            var failedForOpenPage:Boolean = this.pendingModId == this.window.detailsModId;
            this.endPendingAction();
            if(failedForOpenPage)
            {
               this.window.showActionError(Texts.get("error_action_unreadable",parseFailure.message));
            }
            return;
         }
         if(result == null)
         {
            return;
         }
         var modId:int = int(Number(result.modId) || 0);
         if(modId == this.pendingModId)
         {
            this.endPendingAction();
         }
         if(result.ok !== true)
         {
            if(result.modId == null || modId == this.window.detailsModId)
            {
               this.window.showActionError(result.error != null && String(result.error) != "" ? String(result.error) : Texts.get("error_request_refused"));
            }
            return;
         }
         switch(String(result.action))
         {
            case "endorse":
               this.endorsedIds[modId] = true;
               break;
            case "abstain":
               delete this.endorsedIds[modId];
               break;
            case "track":
               this.trackedIds[modId] = true;
               break;
            case "untrack":
               delete this.trackedIds[modId];
               break;
         }
         this.window.setViewerState(this.endorsedIds,this.trackedIds);
      }

      // json: {"modId":287,"canDownload":true,"files":[{"fileId","name","version","category","sizeBytes",
      // "fileName"}],"error":""}. The answer to requestModFiles. canDownload is false for a free account
      // and when no account is logged in. Ignored when the install overlay is not open for that mod.
      public function setModFiles(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            this.window.setModFilesError(Texts.get("error_files_unreadable",parseFailure.message));
            return;
         }
         if(info != null)
         {
            this.window.setModFiles(info);
         }
      }

      // json: {"installed":[{"modId","fileId","version","archives":[],"pendingRestart","updateAvailable"}],
      // "pendingRemoval":[modId,...]}. The full state; it replaces the previous one.
      public function setInstallState(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            trace("setInstallState: " + parseFailure.message);
         }
         if(info == null)
         {
            return;
         }
         this.installedEntries = {};
         for each(var entry:* in info.installed as Array)
         {
            this.installedEntries[int(Number(entry.modId) || 0)] = entry;
         }
         this.removalIds = this.makeIdSet(info.pendingRemoval as Array);
         this.window.setInstallState(this.installedEntries,this.removalIds);
      }

      // json: {"modId","fileId","stage":"download"|"extract"|"install"|"done"|"error"|"cancelled","received",
      // "total","error","skipped":[],"archives":[]}. Shown in the install overlay of that mod.
      public function setInstallProgress(json:String) : void
      {
         var info:Object = null;
         try
         {
            info = JSONSupport.decode(json) as Object;
         }
         catch(parseFailure:Error)
         {
            this.window.setInstallError(Texts.get("error_progress_unreadable",parseFailure.message));
            return;
         }
         if(info == null)
         {
            return;
         }
         this.lastInstallStage = String(info.stage);
         this.lastInstallModId = int(Number(info.modId) || 0);
         this.lastInstallInfo = info;
         this.window.setInstallProgress(info);
      }

      // Closes the install overlay, then the mod page, then the filter panel. Returns true when one was closed, so
      // the plugin can treat pad B as handled.
      public function onCancel() : Boolean
      {
         return this.window.closeTopLayer();
      }
      
      public function setLoading(loading:Boolean) : void
      {
         this.pluginLoading = loading;
         if(!loading)
         {
            this.requestPending = false;
         }
         this.refreshFooter();
      }
      
      // json: array of category names. An empty first entry is added for "no category"; the window draws it
      // as the translated "All", and sendRequest sends no category for index 0.
      public function setCategories(json:String) : void
      {
         var names:Array = null;
         try
         {
            names = JSONSupport.decode(json) as Array;
         }
         catch(parseFailure:Error)
         {
            this.errorText = Texts.get("error_categories_unreadable",parseFailure.message);
         }
         this.categoryNames = [""];
         for each(var categoryName:* in names)
         {
            this.categoryNames.push(String(categoryName));
         }
         this.window.setCategories(this.categoryNames);
         this.window.setAppliedCategory(this.indexOfCategory(this.activeCategoryName));
         this.refreshAll();
      }
      
      // Opens the window the same way the MODS entry does.
      public function show() : void
      {
         this.openWindow();
      }
      
      // Hides the window without telling the game. The game's own Back hides it and returns to the main list.
      public function hide() : void
      {
         this.resetCloseState();
      }
      
      // The plugin calls this when a pad connects or disconnects, and once for each movie load. While a pad
      // is connected the hints show controller glyphs.
      // The plugin sends the main menu entry text in the game's language once per movie load.
      public function setMenuEntryText(text:String) : void
      {
         this.mainMenu.setEntryText(text);
      }

      public function setPadConnected(connected:Boolean) : void
      {
         this.window.setGamepadMode(connected);
      }

      // Buttons the game does not turn into key events: LShoulder, RShoulder (page, or the gallery picture
      // on the mod page), LTrigger, RTrigger (plate of the top bar: the sorts, then Installed), XButton (filter
      // panel; track toggle on the mod page), YButton (endorse toggle, mod page only). Other names are ignored, and so are all of them while the
      // install overlay is open (pad A and B reach it as Enter and Cancel).
      public function onGamepadButton(name:String) : void
      {
         this.lastGamepadButton = name;
         if(!this.window.visible)
         {
            return;
         }
         this.window.setGamepadMode(true);
         if(this.window.isInstallOpen)
         {
            return;
         }
         if(this.window.isDetailsOpen)
         {
            if(name == "LShoulder")
            {
               this.window.moveGallery(-1);
            }
            else if(name == "RShoulder")
            {
               this.window.moveGallery(1);
            }
            else if(name == "YButton")
            {
               this.window.toggleEndorsement();
            }
            else if(name == "XButton")
            {
               this.window.toggleTracking();
            }
            return;
         }
         if(name == "XButton")
         {
            this.window.toggleFilters();
            return;
         }
         if(this.window.isFilterOpen)
         {
            return;
         }
         switch(name)
         {
            case "LShoulder":
               this.changePage(-1);
               break;
            case "RShoulder":
               this.changePage(1);
               break;
            case "LTrigger":
               this.changePlate(-1);
               break;
            case "RTrigger":
               this.changePlate(1);
               break;
         }
      }
      
      // Status text for the plugin log. The plugin writes each line on its own, because one log message
      // is cut at 511 bytes: line 1 is the window state, line 2 the thumbnail counters and methods, then
      // one line per stored thumbnail failure text.
      public function diagnostics() : String
      {
         return "root1=" + (this.root1 != null ? "found" : "missing") + " " + this.mainMenu.describe() + " window=" + (this.window.visible ? "visible" : "hidden") + "/" + (this.windowActivated ? "active" : "inactive") + (this.activationError != "" ? " activationError=" + this.activationError : "") + " page=" + (this.pageReceived ? "received" : "none") + " natives=" + (this.requestPage != null ? "R" : "-") + (this.closeBrowser != null ? "C" : "-") + (this.thumbnailFailed != null ? "T" : "-") + " keys=" + this.window.describeKeys() + " pad=" + this.lastGamepadButton + " reopened=" + this.reopenCount + " escClosed=" + this.escapeCloseCount + "\n" + this.thumbnails.describe() + "\ndetails=" + this.window.describeDetails() + " requestDetails=" + (this.requestDetails != null ? "set" : "null") + " detailImagesOk:" + this.thumbnails.detailOkCount + " detailImagesFailed:" + this.thumbnails.detailFailedCount + "\naccount=" + (this.accountKnown ? "received" : "none") + " loggedIn:" + (this.accountLoggedIn ? "yes" : "no") + " premium:" + (this.accountPremium ? "yes" : "no") + " endorsed:" + this.countIds(this.endorsedIds) + " tracked:" + this.countIds(this.trackedIds) + " pending:" + (this.pendingAction != "" ? this.pendingAction + ":" + this.pendingModId : "none") + " setEndorsement=" + (this.setEndorsement != null ? "set" : "null") + " setTracked=" + (this.setTracked != null ? "set" : "null") + (this.accountError != "" ? " accountError=" + this.accountError : "") + "\ninstall=installed:" + this.countIds(this.installedEntries) + " pendingRemoval:" + this.countIds(this.removalIds) + " stage:" + this.lastInstallStage + (this.lastInstallModId >= 0 ? ":" + this.lastInstallModId : "") + " overlay:" + (this.window.isInstallOpen ? this.window.installModId + "/" + this.window.installStage : "closed") + " installedMode:" + (this.installedMode ? "yes" : "no") + " requestModFiles=" + (this.requestModFiles != null ? "set" : "null") + " installFile=" + (this.installFile != null ? "set" : "null") + " uninstallMod=" + (this.uninstallMod != null ? "set" : "null") + " cancelInstall=" + (this.cancelInstall != null ? "set" : "null") + " requestInstalledPage=" + (this.requestInstalledPage != null ? "set" : "null");
      }
      
      private function onAddedToStage(event:Event) : void
      {
         this.removeEventListener(Event.ADDED_TO_STAGE,this.onAddedToStage);
         this.addEventListener(Event.ENTER_FRAME,this.onEnterFrame);
         // A document loaded by the game has a Loader as parent. Only a standalone player has the stage.
         if(CONFIG::forceTestData || this.parent === this.stage)
         {
            this.startTestMode();
         }
      }
      
      private function onEnterFrame(event:Event) : void
      {
         var now:int = getTimer();
         this.frameCount++;
         this.thumbnails.update();
         if(this.frameCount % MAIN_LIST_CHECK_FRAMES == 0)
         {
            if(this.root1 == null || this.root1.stage == null)
            {
               this.root1 = this.findMenuRoot();
            }
            if(this.root1 != null)
            {
               this.mainMenu.update(this.root1);
            }
         }
         if(this.window.escapeLayerClosed && !this.window.isEscapeHeld && now - this.window.lastEscapeEventAt > ESCAPE_SAME_PRESS_MS)
         {
            this.window.escapeLayerClosed = false;
         }
         if(this.closePending)
         {
            this.advanceClose(now);
         }
         else if(this.windowActivated && (this.backPending || !this.window.visible || !this.window.Active))
         {
            this.backPending = false;
            this.onBackedOut(now);
         }
         if(this.requestPending && now - this.requestSentAt > REQUEST_TIMEOUT_MS)
         {
            this.requestPending = false;
            this.errorText = Texts.get("status_no_answer");
            this.refreshFooter();
         }
         if(this.pendingAction != "" && now - this.pendingSentAt > REQUEST_TIMEOUT_MS)
         {
            this.endPendingAction();
            this.window.showActionError(Texts.get("status_no_answer"));
         }
      }
      
      private function openFromMainMenu() : void
      {
         this.openWindow();
      }
      
      private function openWindow() : void
      {
         this.activationError = "";
         this.window.placeInStage();
         this.window.markOpened(getTimer());
         this.window.visible = true;
         this.refreshAll();
         if(this.root1 == null)
         {
            this.root1 = this.findMenuRoot();
         }
         var activated:Boolean = false;
         if(this.root1 != null)
         {
            try
            {
               this.closePending = false;
               this.activatingGuard = true;
               this.root1.changeActiveComponent(this.guard);
               this.activatingGuard = false;
               this.root1.changeActiveComponent(this.window);
               // The main list stays visible behind a component it does not know; the game shows it again on Back.
               this.root1.MainList.visible = false;
               this.windowActivated = true;
               activated = true;
               this.traceEscape("window opened");
            }
            catch(failure:Error)
            {
               this.activationError = failure.message;
            }
            // Also reached when changeActiveComponent threw between the two calls.
            this.activatingGuard = false;
         }
         else
         {
            this.activationError = "root1 missing";
         }
         if(!activated && !this.testMode)
         {
            // Without an active window the game would not pass Esc or Back to it, so the window would stay
            // open with no way to close it.
            this.restoreMainList();
            this.onWindowClosed();
            return;
         }
         // The plugin drops details, thumbnails and pad buttons while its window flag is false. Only a
         // request sets that flag, so every open sends one, for the page that was shown last.
         this.requestPending = false;
         this.pluginLoading = false;
         this.sendRequest(this.pageOffset);
      }

      // Best effort after a failed activation: MainList becomes visible and active again.
      private function restoreMainList() : void
      {
         if(this.root1 == null)
         {
            return;
         }
         try
         {
            this.root1.MainList.visible = true;
            this.root1.changeActiveComponent(this.root1.MainList);
         }
         catch(failure:Error)
         {
         }
      }

      // The game's Back (pad B, and in a world also Esc) ran openPreviousComponent: the window is hidden and
      // the guard is the active component. A Back of an Esc press that already closed a layer only makes
      // the window active again; otherwise the top layer closes (a running install gets a cancel request
      // first) and the window becomes active again, and with no layer open the window closes. When another
      // component is active, the game left the window by other means and it counts as closed.
      private function onBackedOut(now:int) : void
      {
         var active:* = this.activeComponent();
         this.traceEscape("back: active " + this.describeComponent(active) + ", layer " + this.window.topLayerName);
         if(active !== this.guard)
         {
            this.onWindowClosed();
            return;
         }
         if(this.window.escapeLayerClosed && now - this.window.lastEscapeEventAt <= ESCAPE_SAME_PRESS_MS)
         {
            this.window.escapeLayerClosed = false;
            this.reactivateWindow();
            return;
         }
         if(this.window.closeTopLayer())
         {
            this.reactivateWindow();
            return;
         }
         this.requestClose(now);
      }

      // The game's Back made the guard active (changeActiveComponent gave it the focus). The window is
      // shown again inside that call, so no frame shows the game's menu; onBackedOut decides on the next
      // frame whether it stays. Without this event the next frame still finds the window hidden.
      private function onGuardFocused(event:FocusEvent) : void
      {
         if(this.activatingGuard || !this.windowActivated || this.closePending)
         {
            return;
         }
         this.window.visible = true;
         this.backPending = true;
         this.traceEscape("guard active");
      }

      private function reactivateWindow() : void
      {
         try
         {
            this.window.visible = true;
            this.root1.changeActiveComponent(this.window);
            this.root1.MainList.visible = false;
            this.window.startPulse();
            this.reopenCount++;
            this.traceEscape("window active again");
         }
         catch(failure:Error)
         {
            this.activationError = "reopen: " + failure.message;
            this.onWindowClosed();
            return;
         }
         this.refreshAll();
      }

      // Closes the window once the key press that asked for it is over: after the Esc release (or
      // CLOSE_WAIT_MAX_MS) and CLOSE_DELAY_FRAMES more frames. Until then the window or the guard stays
      // the active component, so the game's Back or Start of that press cannot leave the main menu.
      private function requestClose(now:int) : void
      {
         if(this.closePending)
         {
            return;
         }
         this.closePending = true;
         this.closeRequestedAt = now;
         this.closeDelayFrames = CLOSE_DELAY_FRAMES;
         this.traceEscape("close requested");
      }

      private function advanceClose(now:int) : void
      {
         if(this.window.isEscapeHeld && now - this.closeRequestedAt < CLOSE_WAIT_MAX_MS)
         {
            return;
         }
         if(--this.closeDelayFrames > 0)
         {
            return;
         }
         this.closePending = false;
         var active:* = this.activeComponent();
         this.traceEscape("close: active " + this.describeComponent(active));
         if(active === this.window || active === this.guard)
         {
            try
            {
               this.root1.clearPopouts();
               this.window.visible = false;
               this.guard.visible = false;
               this.root1.changeActiveComponent(this.root1.MainList);
               this.escapeCloseCount++;
            }
            catch(failure:Error)
            {
               this.activationError = "close: " + failure.message;
            }
         }
         this.onWindowClosed();
      }

      private function activeComponent() : *
      {
         try
         {
            return this.root1 != null ? this.root1.ActiveComponent : null;
         }
         catch(failure:Error)
         {
         }
         return null;
      }

      private function describeComponent(component:*) : String
      {
         if(component === this.window)
         {
            return "window";
         }
         if(component === this.guard)
         {
            return "guard";
         }
         var mainListActive:String = "?";
         try
         {
            if(component === this.root1.MainList)
            {
               return "MainList";
            }
            mainListActive = this.root1.MainList.Active ? "yes" : "no";
         }
         catch(failure:Error)
         {
         }
         return (component != null ? String(component.name) : "null") + " (MainList.Active " + mainListActive + ")";
      }

      private function traceEscape(text:String) : void
      {
         this.escapeTrace.push("f" + this.frameCount + " " + text);
         if(this.escapeTrace.length > TRACE_MAX_LINES)
         {
            this.escapeTrace.shift();
         }
      }

      // The plugin calls this every frame and logs the lines as [esc]. Returns "" when nothing happened.
      public function takeTrace() : String
      {
         var text:String = this.escapeTrace.join("; ");
         this.escapeTrace = [];
         return text;
      }

      // The game hid the window (Back goes through openPreviousComponent). closeBrowser lets the plugin
      // undo anything it did on open.
      private function onWindowClosed() : void
      {
         this.traceEscape("window closed");
         this.resetCloseState();
         // The plugin drops the answers of requests that were open when the window closed.
         this.requestPending = false;
         this.pluginLoading = false;
         if(this.closeBrowser != null)
         {
            try
            {
               this.closeBrowser();
            }
            catch(callFailure:Error)
            {
               this.errorText = Texts.get("error_call_failed","closeBrowser",callFailure.message);
            }
         }
      }
      
      // The window and the guard are hidden and nothing waits for a Back or an Esc release any more.
      private function resetCloseState() : void
      {
         this.windowActivated = false;
         this.closePending = false;
         this.backPending = false;
         this.window.escapeLayerClosed = false;
         this.window.visible = false;
         this.guard.visible = false;
         this.window.releaseEscape();
      }

      private function onWindowAction(action:String, item:Object) : void
      {
         switch(action)
         {
            case ModBrowserAction.PAGE_PREVIOUS:
               this.changePage(-1);
               break;
            case ModBrowserAction.PAGE_NEXT:
               this.changePage(1);
               break;
            case ModBrowserAction.SORT_PREVIOUS:
               this.changePlate(-1);
               break;
            case ModBrowserAction.SORT_NEXT:
               this.changePlate(1);
               break;
            case ModBrowserAction.SORT_SET:
               if(!this.requestPending)
               {
                  this.setInstalledMode(false);
                  this.window.sortIndex = int(item.index);
                  this.sendRequest(0);
               }
               break;
            case ModBrowserAction.CATEGORY_APPLY:
               this.setInstalledMode(false);
               this.sendRequest(0);
               break;
            case ModBrowserAction.INSTALLED_TOGGLE:
               this.toggleInstalledMode();
               break;
            case ModBrowserAction.INSTALL_OPEN:
               this.openInstall(int(item.modId));
               break;
            case ModBrowserAction.INSTALL_FILE:
               this.startInstall(int(item.modId),int(item.fileId));
               break;
            case ModBrowserAction.INSTALL_UNINSTALL:
               this.removeMod(int(item.modId));
               break;
            case ModBrowserAction.INSTALL_CANCEL:
               this.stopInstall();
               break;
            case ModBrowserAction.DETAILS_OPEN:
               this.openDetails(int(item.modId));
               break;
            case ModBrowserAction.DETAILS_CLOSE:
               this.closeDetails();
               break;
            case ModBrowserAction.CLOSE:
               this.closeFromEscape();
               break;
            case ModBrowserAction.ENDORSE_TOGGLE:
               this.toggleEndorsement(int(item.modId),String(item.version));
               break;
            case ModBrowserAction.TRACK_TOGGLE:
               this.toggleTracking(int(item.modId));
               break;
            case ModBrowserAction.LOGIN_TOGGLE:
               this.callToggleLogin();
               break;
         }
      }

      private function callToggleLogin() : void
      {
         if(this.toggleLogin == null)
         {
            return;
         }
         try
         {
            this.toggleLogin();
         }
         catch(callFailure:Error)
         {
            this.errorText = Texts.get("error_call_failed","toggleLogin",callFailure.message);
            this.refreshFooter();
         }
      }

      // Endorses the mod, or removes the endorsement when it is endorsed. Ignored while another endorse
      // or track request waits for its answer.
      private function toggleEndorsement(modId:int, version:String) : void
      {
         if(!this.accountLoggedIn || this.pendingAction != "")
         {
            return;
         }
         if(this.setEndorsement == null)
         {
            this.window.showActionError(Texts.get("error_not_available","setEndorsement"));
            return;
         }
         var endorse:Boolean = this.endorsedIds[modId] !== true;
         this.startPendingAction(endorse ? "endorse" : "abstain",modId);
         try
         {
            this.setEndorsement(modId,endorse,version);
         }
         catch(callFailure:Error)
         {
            this.endPendingAction();
            this.window.showActionError(Texts.get("error_call_failed","setEndorsement",callFailure.message));
         }
      }

      // Tracks the mod, or stops tracking it when it is tracked.
      private function toggleTracking(modId:int) : void
      {
         if(!this.accountLoggedIn || this.pendingAction != "")
         {
            return;
         }
         if(this.setTracked == null)
         {
            this.window.showActionError(Texts.get("error_not_available","setTracked"));
            return;
         }
         var track:Boolean = this.trackedIds[modId] !== true;
         this.startPendingAction(track ? "track" : "untrack",modId);
         try
         {
            this.setTracked(modId,track);
         }
         catch(callFailure:Error)
         {
            this.endPendingAction();
            this.window.showActionError(Texts.get("error_call_failed","setTracked",callFailure.message));
         }
      }

      // The install overlay opened: ask the plugin for the files of the mod.
      private function openInstall(modId:int) : void
      {
         // Closing the overlay of a running install asked the plugin to cancel it, but the install can
         // still be running. Its progress is shown instead of the file list, so no second install starts.
         if(this.isInstallRunning() && this.lastInstallModId == modId && this.lastInstallInfo != null)
         {
            this.window.showRunningInstall(this.lastInstallInfo);
            return;
         }
         if(this.requestModFiles == null)
         {
            this.window.setModFilesError(Texts.get("error_not_available","requestModFiles"));
            return;
         }
         try
         {
            this.requestModFiles(modId);
         }
         catch(callFailure:Error)
         {
            this.window.setModFilesError(Texts.get("error_call_failed","requestModFiles",callFailure.message));
         }
      }

      // Calls installFile; the plugin answers with setInstallProgress.
      private function startInstall(modId:int, fileId:int) : void
      {
         if(this.isInstallRunning())
         {
            this.window.setInstallError(Texts.get("install_busy"));
            return;
         }
         if(this.installFile == null)
         {
            this.window.setInstallError(Texts.get("error_not_available","installFile"));
            return;
         }
         try
         {
            this.installFile(modId,fileId);
         }
         catch(callFailure:Error)
         {
            this.window.setInstallError(Texts.get("error_call_failed","installFile",callFailure.message));
         }
      }

      // True from the first progress event of an install until it reports done, error or cancelled.
      private function isInstallRunning() : Boolean
      {
         return InstallPanel.isRunningStage(this.lastInstallStage);
      }

      private function stopInstall() : void
      {
         if(this.cancelInstall == null)
         {
            this.window.setInstallError(Texts.get("error_not_available","cancelInstall"));
            return;
         }
         try
         {
            this.cancelInstall();
         }
         catch(callFailure:Error)
         {
            this.window.setInstallError(Texts.get("error_call_failed","cancelInstall",callFailure.message));
         }
      }

      private function removeMod(modId:int) : void
      {
         if(this.uninstallMod == null)
         {
            this.window.showActionError(Texts.get("error_not_available","uninstallMod"));
            return;
         }
         try
         {
            this.uninstallMod(modId);
         }
         catch(callFailure:Error)
         {
            this.window.showActionError(Texts.get("error_call_failed","uninstallMod",callFailure.message));
         }
      }

      private function setInstalledMode(on:Boolean) : void
      {
         this.installedMode = on;
         this.window.setInstalledMode(on);
         this.refreshHeader();
      }

      // The Installed plate or key L: switch between the installed mods and the Nexus list.
      private function toggleInstalledMode() : void
      {
         if(this.requestPending)
         {
            return;
         }
         if(this.installedMode)
         {
            this.setInstalledMode(false);
            this.sendRequest(0);
            return;
         }
         if(this.requestInstalledPage == null)
         {
            this.errorText = Texts.get("error_not_available","requestInstalledPage");
            this.refreshFooter();
            return;
         }
         this.setInstalledMode(true);
         this.sendRequest(0);
      }

      private function startPendingAction(action:String, modId:int) : void
      {
         this.pendingAction = action;
         this.pendingModId = modId;
         this.pendingSentAt = getTimer();
         this.window.setPendingAction(modId,action);
      }

      private function endPendingAction() : void
      {
         this.pendingAction = "";
         this.pendingModId = -1;
         this.window.setPendingAction(-1,"");
      }

      // [1,5,7] -> {1:true,5:true,7:true}. null gives an empty set.
      private function makeIdSet(ids:Array) : Object
      {
         var set:Object = {};
         for each(var id:* in ids)
         {
            set[int(Number(id) || 0)] = true;
         }
         return set;
      }

      // The number after the first "modId": in an answer that could not be decoded, or -1.
      private function findModIdInText(json:String) : int
      {
         var key:int = json != null ? json.indexOf("\"modId\"") : -1;
         if(key < 0)
         {
            return -1;
         }
         var position:int = json.indexOf(":",key) + 1;
         while(position > 0 && position < json.length && json.charAt(position) == " ")
         {
            position++;
         }
         var digits:String = "";
         while(position > 0 && position < json.length && json.charAt(position) >= "0" && json.charAt(position) <= "9")
         {
            digits += json.charAt(position);
            position++;
         }
         return digits != "" ? int(digits) : -1;
      }

      private function countIds(set:Object) : int
      {
         var count:int = 0;
         for(var key:String in set)
         {
            count++;
         }
         return count;
      }

      // Esc on the grid. The window closes when the key press is over (requestClose).
      private function closeFromEscape() : void
      {
         if(this.windowActivated)
         {
            this.requestClose(getTimer());
         }
         else if(!this.testMode)
         {
            // The window is visible but the game never made it the active component, so no Back will come.
            this.onWindowClosed();
         }
      }

      // The mod page of modId opened: drop the pictures of the page that was open before, then ask the
      // plugin. Without requestDetails the page shows the summary from the list.
      private function openDetails(modId:int) : void
      {
         if(this.detailsModId >= 0)
         {
            this.thumbnails.disposeDetailImages(this.detailsModId);
         }
         this.detailsModId = modId;
         if(this.requestDetails == null)
         {
            this.window.setDetailsUnavailable();
            return;
         }
         try
         {
            this.requestDetails(modId);
         }
         catch(callFailure:Error)
         {
            this.window.setDetails({"error":Texts.get("error_call_failed","requestDetails",callFailure.message)});
         }
      }

      private function closeDetails() : void
      {
         if(this.detailsModId >= 0)
         {
            this.thumbnails.disposeDetailImages(this.detailsModId);
         }
         this.detailsModId = -1;
      }

      private function onThumbnailFailed(modId:int, reason:String) : void
      {
         if(this.thumbnailFailed == null)
         {
            return;
         }
         try
         {
            this.thumbnailFailed(modId,reason);
         }
         catch(callFailure:Error)
         {
            trace("thumbnailFailed failed: " + callFailure.message);
         }
      }
      
      private function changePage(direction:int) : void
      {
         if(this.requestPending || !this.pageReceived)
         {
            return;
         }
         if(direction < 0 && this.pageOffset > 0)
         {
            this.sendRequest(Math.max(0,this.pageOffset - this.pageSize));
         }
         else if(direction > 0 && this.pageOffset + this.pageSize < this.totalCount)
         {
            this.sendRequest(this.pageOffset + this.pageSize);
         }
      }
      
      // LT / RT and Q / E: steps through the plates of the top bar, the sorts and then Installed, and wraps around.
      private function changePlate(direction:int) : void
      {
         if(this.requestPending)
         {
            return;
         }
         var sortCount:int = this.window.sortCount;
         var plateCount:int = sortCount + 1;
         var position:int = this.installedMode ? sortCount : this.window.sortIndex;
         var next:int = (position + direction + plateCount) % plateCount;
         if(next == sortCount)
         {
            this.toggleInstalledMode();
            return;
         }
         this.setInstalledMode(false);
         this.window.sortIndex = next;
         this.sendRequest(0);
      }

      private function sendRequest(offset:int) : void
      {
         if(this.installedMode)
         {
            this.sendInstalledRequest(offset);
            return;
         }
         if(this.requestPage == null)
         {
            this.refreshFooter();
            return;
         }
         var categoryIndex:int = this.window.categoryIndex;
         var category:String = categoryIndex > 0 && categoryIndex < this.categoryNames.length ? String(this.categoryNames[categoryIndex]) : "";
         this.requestPending = true;
         this.requestSentAt = getTimer();
         this.errorText = "";
         try
         {
            this.requestPage(String(SORT_KEYS[this.window.sortIndex]),category,offset);
         }
         catch(callFailure:Error)
         {
            this.requestPending = false;
            this.errorText = Texts.get("error_call_failed","requestPage",callFailure.message);
            this.setInstalledMode(this.pageWasInstalled);
         }
         this.refreshHeader();
         this.refreshFooter();
      }
      
      private function sendInstalledRequest(offset:int) : void
      {
         if(this.requestInstalledPage == null)
         {
            this.refreshFooter();
            return;
         }
         this.requestPending = true;
         this.requestSentAt = getTimer();
         this.errorText = "";
         try
         {
            this.requestInstalledPage(offset);
         }
         catch(callFailure:Error)
         {
            this.requestPending = false;
            this.errorText = Texts.get("error_call_failed","requestInstalledPage",callFailure.message);
            this.setInstalledMode(this.pageWasInstalled);
         }
         this.refreshHeader();
         this.refreshFooter();
      }

      private function indexOfCategory(name:String) : int
      {
         if(name == "")
         {
            return 0;
         }
         var index:int = this.categoryNames.indexOf(name);
         return index >= 0 ? index : 0;
      }
      
      // root1 is the object with MainList and changeActiveComponent. The plugin adds the Loader to root1,
      // so it is normally this.parent.parent. The parent chain is checked first, then the stage's children.
      private function findMenuRoot() : *
      {
         var node:DisplayObject = this;
         while(node != null)
         {
            if(this.isMenuRoot(node))
            {
               return node;
            }
            node = node.parent;
         }
         if(this.stage == null)
         {
            return null;
         }
         for(var i:int = 0; i < this.stage.numChildren; i++)
         {
            if(this.isMenuRoot(this.stage.getChildAt(i)))
            {
               return this.stage.getChildAt(i);
            }
         }
         return null;
      }
      
      private function isMenuRoot(node:*) : Boolean
      {
         try
         {
            return node.MainList != null && node.changeActiveComponent is Function;
         }
         catch(readFailure:Error)
         {
         }
         return false;
      }
      
      private function refreshAll() : void
      {
         this.refreshHeader();
         this.refreshDetail();
         this.refreshFooter();
      }

      // The total belongs to the list of the last page. While the other list is requested the count is hidden.
      private function refreshHeader() : void
      {
         this.window.setTotal(this.installedMode != this.pageWasInstalled ? -1 : this.totalCount);
      }

      // The window draws the cards itself; only the text for an empty page comes from here.
      private function refreshDetail() : void
      {
         var empty:Boolean = this.window.modCount == 0 && this.pageReceived && !this.requestPending && !this.pluginLoading;
         this.window.setEmptyText(empty ? (this.installedMode ? Texts.get("status_no_installed") : Texts.get("status_no_mods")) : "");
      }

      private function refreshFooter() : void
      {
         var nativeReady:Boolean = this.requestPage != null && this.closeBrowser != null;
         this.window.setNativeReady(nativeReady);
         var pageCount:int = this.pageReceived ? Math.max(1,Math.ceil(this.totalCount / this.pageSize)) : 0;
         this.window.setPaging(int(this.pageOffset / this.pageSize),pageCount);
         var parts:Array = [];
         if(this.errorText != "")
         {
            parts.push(Texts.get("status_error",this.errorText));
         }
         if(this.requestPending || this.pluginLoading)
         {
            parts.push(Texts.get("status_loading"));
         }
         if(this.cachedAgeSeconds >= 0)
         {
            parts.push(Texts.get("status_cached",this.formatAge(this.cachedAgeSeconds)));
         }
         this.window.setStatus(parts.join("   "),this.errorText != "");
      }

      private function formatAge(seconds:Number) : String
      {
         if(seconds < 90)
         {
            return Texts.get("status_age_seconds",Math.round(seconds));
         }
         if(seconds < 5400)
         {
            return Texts.get("status_age_minutes",Math.round(seconds / 60));
         }
         if(seconds < 129600)
         {
            return Texts.get("status_age_hours",Math.round(seconds / 3600));
         }
         return Texts.get("status_age_days",Math.round(seconds / 86400));
      }

      // Fills the window with 30 fixed mods so the layout, paging and thumbnails can be checked without
      // the plugin. The native functions are replaced with stubs: requestPage answers with a page built
      // from TEST_MODS, the others print what the plugin would receive.
      private function startTestMode() : void
      {
         this.testMode = true;
         var self:ModBrowser = this;
         this.requestPage = function(sort:String, category:String, offset:int):void
         {
            trace("requestPage",sort,category,offset);
            self.setPage(self.buildTestPage(category,offset));
         };
         this.closeBrowser = function():void
         {
            trace("closeBrowser");
         };
         this.thumbnailFailed = function(modId:int, reason:String):void
         {
            trace("thumbnailFailed",modId,reason);
         };
         this.requestDetails = function(modId:int):void
         {
            trace("requestDetails",modId);
            self.answerTestDetails(modId);
         };
         this.setEndorsement = function(modId:int, endorse:Boolean, version:String):void
         {
            trace("setEndorsement",modId,endorse,version);
            self.answerTestAction(modId,endorse ? "endorse" : "abstain");
         };
         this.setTracked = function(modId:int, track:Boolean):void
         {
            trace("setTracked",modId,track);
            self.answerTestAction(modId,track ? "track" : "untrack");
         };
         this.requestModFiles = function(modId:int):void
         {
            trace("requestModFiles",modId);
            self.answerTestModFiles(modId);
         };
         this.installFile = function(modId:int, fileId:int):void
         {
            trace("installFile",modId,fileId);
            self.runTestInstall(modId,fileId);
         };
         this.uninstallMod = function(modId:int):void
         {
            trace("uninstallMod",modId);
            delete self.testInstalled[modId];
            if(self.testRemoval.indexOf(modId) < 0)
            {
               self.testRemoval.push(modId);
            }
            self.setInstallState(self.buildTestInstallState());
         };
         this.cancelInstall = function():void
         {
            trace("cancelInstall");
            self.cancelTestInstall();
         };
         this.requestInstalledPage = function(offset:int):void
         {
            trace("requestInstalledPage",offset);
            self.setPage(self.buildTestPage("",offset,true));
         };
         this.setCategories("[\"User Interface\",\"Gameplay\",\"Visuals\",\"Audio\",\"Utilities\"]");
         this.setAccount("{\"loggedIn\":true,\"name\":\"TestUser\",\"premium\":true,\"error\":\"\"}");
         this.setViewerState("{\"endorsed\":[287,2,20],\"tracked\":[1,287,5,14]}");
         this.setInstallState(this.buildTestInstallState());
         this.setPage(this.buildTestPage("",0));
         this.sendTestThumbnails();
         this.show();
      }
      
      // Answers requestModFiles after 300 ms. Mod 1 answers like a free account (canDownload false), every
      // other mod like a Premium account with three files, listed out of order.
      private function answerTestModFiles(modId:int) : void
      {
         var self:ModBrowser = this;
         var timer:Timer = new Timer(300,1);
         timer.addEventListener(TimerEvent.TIMER_COMPLETE,function(event:TimerEvent):void
         {
            var files:String = "[{\"fileId\":7,\"name\":\"SFE Hotfix\",\"version\":\"0.0.117\",\"category\":\"UPDATE\",\"sizeBytes\":262144,\"fileName\":\"SFE-Hotfix-287-0-0-117.zip\"},"
               + "{\"fileId\":3,\"name\":\"SFE Sounds\",\"version\":\"0.0.116\",\"category\":\"OPTIONAL\",\"sizeBytes\":3145728,\"fileName\":\"SFE-Sounds-287-0-0-116.zip\"},"
               + "{\"fileId\":1,\"name\":\"SFE\",\"version\":\"0.0.116\",\"category\":\"MAIN\",\"sizeBytes\":1450579,\"fileName\":\"SFE-287-0-0-116.zip\"}]";
            var canDownload:Boolean = modId != 1;
            self.setModFiles("{\"modId\":" + modId + ",\"canDownload\":" + (canDownload ? "true" : "false") + ",\"files\":" + (canDownload ? files : "[]") + ",\"error\":\"\"}");
         });
         timer.start();
      }

      // Drives setInstallProgress like the plugin: download 0 to 100% in 10% steps every 250 ms, then
      // extract and install (4 ticks each), then done with two skipped files. The mod is added to the
      // installed set when it ends. cancelTestInstall stops it.
      private function runTestInstall(modId:int, fileId:int) : void
      {
         this.cancelTestInstall(false);
         var self:ModBrowser = this;
         this.testInstallTick = 0;
         this.testInstallTimer = new Timer(250);
         this.testInstallTimer.addEventListener(TimerEvent.TIMER,function(event:TimerEvent):void
         {
            var tick:int = self.testInstallTick++;
            var head:String = "{\"modId\":" + modId + ",\"fileId\":" + fileId + ",\"stage\":\"";
            if(tick <= 10)
            {
               self.setInstallProgress(head + "download\",\"received\":" + Math.round(TEST_DOWNLOAD_BYTES * tick / 10) + ",\"total\":" + TEST_DOWNLOAD_BYTES + ",\"error\":\"\",\"skipped\":[],\"archives\":[]}");
            }
            else if(tick <= 14)
            {
               self.setInstallProgress(head + "extract\",\"received\":0,\"total\":0,\"error\":\"\",\"skipped\":[],\"archives\":[]}");
            }
            else if(tick <= 18)
            {
               self.setInstallProgress(head + "install\",\"received\":0,\"total\":0,\"error\":\"\",\"skipped\":[],\"archives\":[]}");
            }
            else
            {
               self.testInstallTimer.stop();
               self.testInstallTimer = null;
               self.testInstalled[modId] = {"fileId":fileId,"version":"0.0.116","archives":["SFE - Main.ba2"],"pendingRestart":true,"updateAvailable":false};
               var removed:int = self.testRemoval.indexOf(modId);
               if(removed >= 0)
               {
                  self.testRemoval.splice(removed,1);
               }
               self.setInstallState(self.buildTestInstallState());
               self.setInstallProgress(head + "done\",\"received\":0,\"total\":0,\"error\":\"\",\"skipped\":[\"dxgi.dll\",\"readme.txt\"],\"archives\":[\"SFE - Main.ba2\"]}");
            }
         });
         this.testInstallTimer.start();
      }

      // Stops the test install. With report true it sends the "cancelled" event like the plugin.
      private function cancelTestInstall(report:Boolean = true) : void
      {
         if(this.testInstallTimer == null)
         {
            return;
         }
         this.testInstallTimer.stop();
         this.testInstallTimer = null;
         if(report)
         {
            this.setInstallProgress("{\"modId\":" + this.window.installModId + ",\"fileId\":0,\"stage\":\"cancelled\",\"received\":0,\"total\":0,\"error\":\"\",\"skipped\":[],\"archives\":[]}");
         }
      }

      private function buildTestInstallState() : String
      {
         var items:Array = [];
         for(var key:String in this.testInstalled)
         {
            var entry:Object = this.testInstalled[key];
            items.push("{\"modId\":" + key + ",\"fileId\":" + entry.fileId + ",\"version\":\"" + entry.version + "\",\"archives\":[\"" + entry.archives.join("\",\"") + "\"],\"pendingRestart\":" + (entry.pendingRestart ? "true" : "false") + ",\"updateAvailable\":" + (entry.updateAvailable ? "true" : "false") + "}");
         }
         return "{\"installed\":[" + items.join(",") + "],\"pendingRemoval\":[" + this.testRemoval.join(",") + "]}";
      }

      // Answers setEndorsement and setTracked after 600 ms with setActionResult, like the plugin would.
      // Endorsing mod 1 fails with a sample Nexus message; every other request succeeds.
      private function answerTestAction(modId:int, action:String) : void
      {
         var self:ModBrowser = this;
         var timer:Timer = new Timer(600,1);
         timer.addEventListener(TimerEvent.TIMER_COMPLETE,function(event:TimerEvent):void
         {
            var refused:Boolean = action == "endorse" && modId == 1;
            self.setActionResult("{\"modId\":" + modId + ",\"action\":\"" + action + "\",\"ok\":" + (refused ? "false" : "true") + ",\"error\":\"" + (refused ? "You must download the mod from Nexus before you can endorse it." : "") + "\"}");
         });
         timer.start();
      }

      // A page of up to DEFAULT_PAGE_SIZE mods. Without a category the 30 test mods form two pages
      // under a total of 3,280; with a category only the mods of that category are listed.
      private function buildTestPage(category:String, offset:int, installedOnly:Boolean = false) : String
      {
         var pool:Array = [];
         for each(var row:Array in TEST_MODS)
         {
            if(installedOnly ? (this.testInstalled[row[0]] != null || this.testRemoval.indexOf(row[0]) >= 0) : (category == "" || row[8] == category))
            {
               pool.push(row);
            }
         }
         var start:int = category == "" && !installedOnly ? int(offset / DEFAULT_PAGE_SIZE) % 2 * DEFAULT_PAGE_SIZE : offset;
         var modJson:Array = [];
         for each(var item:Array in pool.slice(start,start + DEFAULT_PAGE_SIZE))
         {
            modJson.push("{\"modId\":" + item[0] + ",\"name\":\"" + item[1] + "\",\"author\":\"" + item[2] + "\",\"version\":\"" + item[3] + "\",\"summary\":\"" + item[4] + "\",\"endorsements\":" + item[5] + ",\"downloads\":" + item[6] + ",\"updatedAt\":\"" + item[7] + "\",\"createdAt\":\"" + (int(String(item[7]).substr(0,4)) - 1) + String(item[7]).substr(4) + "\",\"fileSize\":" + TEST_FILE_SIZES[int(item[0]) % TEST_FILE_SIZES.length] + ",\"category\":\"" + item[8] + "\",\"thumbnailUrl\":\"\"}");
         }
         return "{\"query\":{\"sort\":\"" + (installedOnly ? "installed" : "endorsements") + "\",\"category\":\"" + category + "\",\"offset\":" + start + ",\"count\":" + DEFAULT_PAGE_SIZE + "},\"totalCount\":" + (category == "" && !installedOnly ? 3280 : pool.length) + ",\"mods\":[" + modJson.join(",") + "],\"error\":\"\",\"cachedAgeSeconds\":-1}";
      }
      
      // Gradient thumbnails through the "bgra" path: mods 287, 1, 2, 3, 4 and 5 are on the first page,
      // mod 20 is on the second page and is stored without being shown until that page arrives. Mod 6
      // gets bytes that are not an image, which exercises the "encoded" failure path. Mods 7 and 8 get
      // the embedded SWF through the "encoded" success path.
      private function sendTestThumbnails() : void
      {
         for each(var modId:int in [287,1,2,3,4,5,20])
         {
            this.setThumbnail(modId,"bgra",this.makeTestThumbnail(modId));
         }
         this.setThumbnail(6,"encoded",Base64Bytes.encode(new ByteArray()) + "bm90IGFuIGltYWdl");
         var encodedPicture:String = Base64Bytes.encode(ByteArray(new EncodedTestSwf()));
         this.setThumbnail(7,"encoded",encodedPicture);
         this.setThumbnail(8,"encoded",encodedPicture);
      }
      
      // Answers requestDetails after a short delay, like the plugin would: setDetails with long text that
      // scrolls, six tags and four pictures, then the pictures as generated "bgra" images; picture 2 is
      // the embedded "encoded" SWF.
      private function answerTestDetails(modId:int) : void
      {
         var self:ModBrowser = this;
         var timer:Timer = new Timer(400,1);
         timer.addEventListener(TimerEvent.TIMER_COMPLETE,function(event:TimerEvent):void
         {
            self.setDetails(self.buildTestDetails(modId));
            for(var index:int = 0; index < 4; index++)
            {
               if(index == 2)
               {
                  self.setDetailImage(modId,index,"encoded",Base64Bytes.encode(ByteArray(new EncodedTestSwf())));
                  continue;
               }
               self.setDetailImage(modId,index,"bgra",self.makeTestThumbnail(modId * 10 + index,192,108));
            }
         });
         timer.start();
      }

      private function buildTestDetails(modId:int) : String
      {
         var paragraph:String = "This mod adds a long description so the mod page has to scroll. It repeats the same sentence several times to fill the area and to show how the text wraps and how the scroll bar thumb moves. ";
         var blocks:Array = [
            "{\"type\":\"heading\",\"text\":\"Purpose\"}",
            "{\"type\":\"paragraph\",\"text\":\"" + paragraph + paragraph + "\"}",
            "{\"type\":\"heading\",\"text\":\"Features\"}",
            "{\"type\":\"list\",\"items\":[\"First feature with a line that is long enough to wrap onto a second line in the description area of the mod page\",\"Second feature\",\"Third feature\",\"Fourth feature that also has to wrap onto a second line because it is written with many words\"]}",
            "{\"type\":\"heading\",\"text\":\"Installation\"}",
            "{\"type\":\"paragraph\",\"text\":\"" + paragraph + "\"}",
            "{\"type\":\"paragraph\",\"text\":\"" + paragraph + paragraph + paragraph + "\"}",
            "{\"type\":\"heading\",\"text\":\"Support\"}",
            "{\"type\":\"list\",\"items\":[\"Report problems on the mod page\",\"Check the log file first\"]}",
            "{\"type\":\"paragraph\",\"text\":\"" + paragraph + paragraph + "\"}"
         ];
         return "{\"modId\":" + modId + ",\"name\":\"\",\"author\":\"\",\"version\":\"\",\"updatedAt\":\"2026-03-17T20:04:30Z\",\"createdAt\":\"2025-01-09T10:00:00Z\",\"fileSize\":1417,\"downloads\":651246,\"endorsements\":9949,\"tags\":[\"Gameplay\",\"English\",\"Quality of Life\",\"User Interface\",\"Scripts\",\"Framework\"],\"blocks\":[" + blocks.join(",") + "],\"imageCount\":4,\"error\":\"\"}";
      }
      
      // "96,54," plus base64 of 96 x 54 pixels, ARGB, from a two-colour gradient that depends on seed.
      // The mod page test pictures use 192 x 108.
      private function makeTestThumbnail(seed:int, width:int = 96, height:int = 54) : String
      {
         var first:uint = (((seed * 47) & 0xFF) << 16) | (((seed * 91) & 0xFF) << 8) | ((seed * 13) & 0xFF);
         var second:uint = first ^ 0xFFFFFF;
         var shape:Shape = new Shape();
         var box:Matrix = new Matrix();
         box.createGradientBox(width,height,(seed % 8) * Math.PI / 4,0,0);
         shape.graphics.beginGradientFill(GradientType.LINEAR,[first,second],[1,1],[0,255],box);
         shape.graphics.drawRect(0,0,width,height);
         shape.graphics.endFill();
         var bitmap:BitmapData = new BitmapData(width,height,false,0);
         bitmap.draw(shape);
         var pixels:ByteArray = bitmap.getPixels(bitmap.rect);
         bitmap.dispose();
         return width + "," + height + "," + Base64Bytes.encode(pixels);
      }
   }
}

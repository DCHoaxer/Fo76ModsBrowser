package
{
   import flash.events.Event;
   
   // Adds the BROWSE MODS entry to the main list of seventysixmenu.swf and reports when it is accepted.
   // The game replaces MainList.MenuList_mc.List_mc.MenuListData on native updates, so update()
   // inserts the entry again whenever it is missing. root1 is a sealed class: nothing is added to it,
   // only existing members are read, and MenuListData, selectedIndex and visible are assigned.
   public final class MainMenuLink
   {
      
      public static const ENTRY_KEYWORD:String = "xscal_mods";
      
      // An action the game does not know: its accept handler plays the OK sound and does nothing else.
      public static const ENTRY_ACTION:String = "xScalModBrowser";
      
      // Until the plugin sends the text in the game's language (setEntryText).
      public static const DEFAULT_ENTRY_TEXT:String = "BROWSE MODS";
      
      // The entry goes in front of Photo Gallery (dataKeyword seen in the log). A list without it gets the
      // entry after Settings.
      private static const GALLERY_KEYWORD:String = "WorldData::OpenPhotoGallery";

      // Inferred from SeventySixMenu.as (OpenSubMenu compares Data to it), not seen at run time.
      private static const SETTINGS_KEYWORD:String = "SettingsMenuListData";
      
      private static const SETTINGS_ACTION:String = "OpenSubMenu";
      
      private static const ACCEPT_EVENT:String = "MenuAccept";
      
      private var onModsAccepted:Function = null;
      
      private var listenedMainList:* = null;
      
      private var listenerAdded:Boolean = false;
      
      private var entryPresent:Boolean = false;
      
      private var insertCount:int = 0;
      
      // Where the last insert put the entry: "gallery", "settings", "settings-fallback" or "none".
      private var anchorMatch:String = "none";
      
      private var lastAcceptData:String = "";
      
      private var lastError:String = "";

      private var entryText:String = DEFAULT_ENTRY_TEXT;
      
      public function MainMenuLink(acceptedCallback:Function)
      {
         super();
         this.onModsAccepted = acceptedCallback;
      }
      
      // One-line status for the plugin log.
      public function describe() : String
      {
         return "entry=" + (this.entryPresent ? "present" : "missing") + " inserted=" + this.insertCount + " anchor=" + this.anchorMatch + " listener=" + (this.listenerAdded ? "added" : "no") + " lastAccept=" + (this.lastAcceptData != "" ? this.lastAcceptData : "none") + (this.lastError != "" ? " error=" + this.lastError : "");
      }
      
      // The text of the entry, upper case. An entry already in the list gets it at once.
      public function setEntryText(text:String) : void
      {
         if(text == "" || text == this.entryText)
         {
            return;
         }
         this.entryText = text;
         if(this.listenedMainList == null)
         {
            return;
         }
         try
         {
            for each(var item:* in this.listenedMainList.MenuList_mc.List_mc.MenuListData)
            {
               if(item != null && item.dataKeyword == ENTRY_KEYWORD)
               {
                  item.text = text;
                  this.listenedMainList.MenuList_mc.SetIsDirty();
               }
            }
         }
         catch(failure:Error)
         {
            this.lastError = "entry text: " + failure.message;
         }
      }

      public function update(root1:*) : void
      {
         this.lastError = "";
         try
         {
            var mainList:* = root1.MainList;
            if(mainList == null)
            {
               this.lastError = "root1.MainList missing";
               return;
            }
            this.addAcceptListener(mainList);
            this.insertEntry(mainList);
         }
         catch(failure:Error)
         {
            this.lastError = failure.message;
         }
      }
      
      private function addAcceptListener(mainList:*) : void
      {
         // The main list object changes when the movie is rebuilt; listen on the new one.
         if(mainList === this.listenedMainList)
         {
            return;
         }
         mainList.addEventListener(ACCEPT_EVENT,this.onMenuAccept);
         this.listenedMainList = mainList;
         this.listenerAdded = true;
      }
      
      private function onMenuAccept(event:Event) : void
      {
         var data:* = null;
         try
         {
            data = event["Data"];
         }
         catch(failure:Error)
         {
            this.lastError = "MenuAccept without Data: " + failure.message;
            return;
         }
         this.lastAcceptData = String(data);
         if(data == ENTRY_KEYWORD && this.onModsAccepted != null)
         {
            this.onModsAccepted();
         }
      }
      
      private function insertEntry(mainList:*) : void
      {
         var list:* = mainList.MenuList_mc.List_mc;
         var data:* = list.MenuListData;
         if(data == null)
         {
            return;
         }
         var count:int = int(data.length);
         var galleryIndex:int = -1;
         var settingsIndex:int = -1;
         var fallbackIndex:int = -1;
         var item:*;
         var i:int;
         for(i = 0; i < count; i++)
         {
            item = data[i];
            if(item == null)
            {
               continue;
            }
            if(item.dataKeyword == ENTRY_KEYWORD)
            {
               this.entryPresent = true;
               return;
            }
            if(galleryIndex < 0 && item.dataKeyword == GALLERY_KEYWORD)
            {
               galleryIndex = i;
            }
            if(settingsIndex < 0 && item.dataKeyword == SETTINGS_KEYWORD)
            {
               settingsIndex = i;
            }
            if(fallbackIndex < 0 && item.action == SETTINGS_ACTION && String(item.text).toUpperCase().indexOf("SETTINGS") >= 0)
            {
               fallbackIndex = i;
            }
         }
         this.entryPresent = false;
         // The entry takes position insertIndex; the anchor item lends it its entryStyle and image, because
         // MainMenuEntry switches its frame by them.
         var anchorIndex:int;
         var insertIndex:int;
         if(galleryIndex >= 0)
         {
            this.anchorMatch = "gallery";
            anchorIndex = galleryIndex;
            insertIndex = galleryIndex;
         }
         else
         {
            this.anchorMatch = settingsIndex >= 0 ? "settings" : (fallbackIndex >= 0 ? "settings-fallback" : "none");
            anchorIndex = settingsIndex >= 0 ? settingsIndex : fallbackIndex;
            insertIndex = anchorIndex + 1;
         }
         if(anchorIndex < 0)
         {
            return;
         }
         var anchor:* = data[anchorIndex];
         var entry:Object = {"text":this.entryText,"action":ENTRY_ACTION,"dataKeyword":ENTRY_KEYWORD,"disabled":false};
         if(anchor.entryStyle != null)
         {
            entry.entryStyle = anchor.entryStyle;
         }
         if(anchor.image != null)
         {
            entry.image = anchor.image;
         }
         var rebuilt:Array = [];
         for(i = 0; i < count; i++)
         {
            if(i == insertIndex)
            {
               rebuilt.push(entry);
            }
            rebuilt.push(data[i]);
         }
         if(insertIndex >= count)
         {
            rebuilt.push(entry);
         }
         var selected:int = int(list.selectedIndex);
         list.MenuListData = rebuilt;
         // Same redraw WorldHop uses: SetIsDirty makes the list rebuild its entries on the next frame.
         mainList.MenuList_mc.SetIsDirty();
         if(selected >= 0)
         {
            list.selectedIndex = selected >= insertIndex ? selected + 1 : selected;
         }
         this.entryPresent = true;
         this.insertCount++;
      }
   }
}

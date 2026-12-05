package
{
   // Action names the window sends to ModBrowser. The window keeps selection, focus and the details
   // page itself; these are the actions that change the request.
   public final class ModBrowserAction
   {
      
      public static const PAGE_PREVIOUS:String = "pagePrevious";
      
      public static const PAGE_NEXT:String = "pageNext";
      
      public static const SORT_PREVIOUS:String = "sortPrevious";
      
      public static const SORT_NEXT:String = "sortNext";
      
      // item: {index}. ModBrowser stores it in the window's sortIndex before it sends the request.
      public static const SORT_SET:String = "sortSet";
      
      // item: {index}. The window has already stored the index in categoryIndex.
      public static const CATEGORY_APPLY:String = "categoryApply";
      
      // item: {modId}. The mod page was opened; ModBrowser calls requestDetails.
      public static const DETAILS_OPEN:String = "detailsOpen";
      
      // item: {modId}. The mod page was closed; ModBrowser disposes its pictures.
      public static const DETAILS_CLOSE:String = "detailsClose";

      // Esc on the grid with no mod page or filter panel open. ModBrowser closes the window.
      public static const CLOSE:String = "close";

      // item: {modId, version}. The user asked to endorse the open mod, or to remove the endorsement.
      // ModBrowser decides which from the viewer state and calls setEndorsement.
      public static const ENDORSE_TOGGLE:String = "endorseToggle";

      // item: {modId, version}. The user asked to track or untrack the open mod; ModBrowser calls setTracked.
      public static const TRACK_TOGGLE:String = "trackToggle";
      
      // item: {modId}. The install overlay opened; ModBrowser calls requestModFiles.
      public static const INSTALL_OPEN:String = "installOpen";

      // item: {modId, fileId}. Install a Nexus file (installFile).
      public static const INSTALL_FILE:String = "installFile";

      // item: {modId}. Remove the installed mod (uninstallMod).
      public static const INSTALL_UNINSTALL:String = "installUninstall";

      // Stop the running install (cancelInstall).
      public static const INSTALL_CANCEL:String = "installCancel";

      // Switch between the list from Nexus and the list of installed mods (requestInstalledPage).
      public static const INSTALLED_TOGGLE:String = "installedToggle";

      // N on the grid or a click on the account label: start the browser login, cancel it, or log out
      // (toggleLogin). Sent only while the plugin offers the login.
      public static const LOGIN_TOGGLE:String = "loginToggle";

      public function ModBrowserAction()
      {
         super();
         throw new Error("ModBrowserAction is a constant list.");
      }
   }
}

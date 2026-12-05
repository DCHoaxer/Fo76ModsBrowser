package
{
   // Text of the window. DEFAULTS holds the English text of every key. The plugin sends the texts of the
   // chosen language with ModBrowser.setTexts; load copies the ones that have a key here, and get returns
   // them. A key that was not loaded, or loaded as an empty string, gives the English text.
   // Text with values has {0}, {1}, ... in its place; get replaces them with its arguments.
   // Key names start with the area: hint_, sort_, top_, filter_, card_, details_, account_, install_,
   // status_ and error_. The same keys are in ModBrowser_lang.json.
   public final class Texts
   {

      private static const DEFAULTS:Object = {
         "hint_key_arrows":"Arrows",
         "hint_key_up_down":"Up/Down",
         "hint_key_left_right":"Left/Right",
         "hint_select":"Select",
         "hint_details":"Details",
         "hint_filters":"Filters",
         "hint_sort":"Sort",
         "hint_page":"Page",
         "hint_installed":"Installed",
         "hint_back":"Back",
         "hint_apply":"Apply",
         "hint_close":"Close",
         "hint_images":"Images",
         "hint_cancel":"Cancel",
         "hint_files":"Files",
         "hint_install":"Install",
         "hint_update":"Update",
         "hint_uninstall":"Uninstall",
         "hint_reinstall_uninstall":"Reinstall/Uninstall",
         "sort_new":"New",
         "sort_updated":"Updated",
         "sort_downloads":"Downloads",
         "sort_popular":"Popular",
         "top_show_filters":"Show filters",
         "top_installed":"Installed",
         "top_found_mods":"Found {0} mods",
         "top_found_one":"Found {0} mod",
         "top_found_installed_mods":"Found {0} installed mods",
         "top_found_installed_one":"Found {0} installed mod",
         "account_logged_in":"Logged in as {0}",
         "account_logged_in_premium":"Logged in as {0} - Premium",
         "account_not_logged_in":"Not logged in",
         "account_log_in_key":"N: log in",
         "account_log_out_key":"N: log out",
         "account_login_pending":"Log in to Nexus Mods in your browser - N: cancel",
         "filter_title":"Filters",
         "filter_all":"All",
         "card_installed":"INSTALLED",
         "card_update":"UPDATE",
         "card_removed":"REMOVED",
         "details_author":"Author:",
         "details_last_updated":"Last updated:",
         "details_version":"Version:",
         "details_tags":"Tags:",
         "details_file_size":"File size",
         "details_downloads":"Downloads",
         "details_endorsements":"Endorsements",
         "details_added":"Added",
         "details_endorsed_by_you":"{0} (you)",
         "details_unavailable":"No details available",
         "details_no_account":"Add your Nexus API key to ModBrowser.json to endorse and track",
         "details_endorse":"Endorse",
         "details_remove_endorsement":"Remove endorsement",
         "details_endorsing":"Endorsing...",
         "details_removing_endorsement":"Removing endorsement...",
         "details_track":"Track",
         "details_untrack":"Untrack",
         "details_tracking":"Tracking...",
         "details_untracking":"Untracking...",
         "install_title":"Install {0}",
         "install_no_premium":"Installing mods in game needs Nexus Premium.",
         "install_not_logged_in":"Log in with your Nexus API key (ModBrowser.json) to install mods.",
         "install_no_files":"No files are listed for this mod.",
         "install_file_installed":"{0} (installed)",
         "install_category_main":"MAIN",
         "install_category_optional":"OPTIONAL",
         "install_category_update":"UPDATE",
         "install_cancelling":"Cancelling...",
         "install_downloading":"Downloading {0}% ({1} / {2} MB)",
         "install_downloading_unknown":"Downloading ({0} MB)",
         "install_extracting":"Extracting...",
         "install_installing":"Installing...",
         "install_done":"Installed. Restart the game to load it.",
         "install_done_files":"Installed: {0}. Restart the game to load it.",
         "install_skipped":"Skipped (not .ba2): {0}",
         "install_cancelled":"Cancelled.",
         "install_busy":"Another install is still running.",
         "install_failed":"The install failed.",
         "install_uninstall_notice":"Uninstall requested. Restart the game to finish removing it.",
         "status_loading":"Loading...",
         "status_cached":"Cached {0} ago",
         "status_error":"Error: {0}",
         "status_waiting":"Waiting for xScal",
         "status_no_answer":"No answer from xScal",
         "status_no_mods":"No mods on this page",
         "status_no_installed":"No installed mods",
         "status_age_seconds":"{0} s",
         "status_age_minutes":"{0} min",
         "status_age_hours":"{0} h",
         "status_age_days":"{0} days",
         "error_page_unreadable":"Page data could not be read: {0}",
         "error_categories_unreadable":"Category list could not be read: {0}",
         "error_details_unreadable":"Details could not be read: {0}",
         "error_account_unreadable":"Account data could not be read: {0}",
         "error_action_unreadable":"Action result could not be read: {0}",
         "error_files_unreadable":"File list could not be read: {0}",
         "error_progress_unreadable":"Install progress could not be read: {0}",
         "error_request_refused":"Nexus did not accept the request",
         "error_call_failed":"{0} failed: {1}",
         "error_not_available":"Not available: {0} is not set"
      };

      private static var loaded:Object = {};

      public function Texts()
      {
         super();
         throw new Error("Texts is a static text list.");
      }

      // Text of the key with {0}, {1}, ... replaced by the arguments. A placeholder without an argument
      // stays as written. An unknown key gives the key itself.
      public static function get(key:String, ... args) : String
      {
         var text:String = loaded[key] as String;
         if(text == null || text == "")
         {
            text = DEFAULTS[key] as String;
         }
         if(text == null)
         {
            return key;
         }
         if(args.length == 0)
         {
            return text;
         }
         // One pass over the text, so an inserted value that holds "{1}" is not replaced again. Scaleform's
         // String.replace does not call a replacement function; it inserts the function's text.
         var result:String = "";
         var start:int = 0;
         var open:int = text.indexOf("{",start);
         while(open >= 0)
         {
            var close:int = text.indexOf("}",open + 1);
            if(close < 0)
            {
               break;
            }
            var digits:String = text.substring(open + 1,close);
            var position:int = digits.length > 0 && digits.length <= 2 && !isNaN(Number(digits)) && digits.indexOf(".") < 0 && digits.indexOf("-") < 0 && digits.indexOf(" ") < 0 ? int(digits) : -1;
            if(position >= 0 && position < args.length)
            {
               result += text.substring(start,open) + String(args[position]);
               start = close + 1;
               open = text.indexOf("{",start);
            }
            else
            {
               open = text.indexOf("{",open + 1);
            }
         }
         return result + text.substring(start);
      }

      // Replaces the loaded texts with the string values of source whose key is in DEFAULTS. Other keys
      // and values that are not strings are skipped.
      public static function load(source:Object) : void
      {
         var texts:Object = {};
         if(source != null)
         {
            for(var key:String in source)
            {
               if(DEFAULTS.hasOwnProperty(key) && source[key] is String)
               {
                  texts[key] = source[key];
               }
            }
         }
         loaded = texts;
      }
   }
}

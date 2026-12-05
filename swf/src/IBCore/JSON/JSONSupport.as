package IBCore.JSON
{
   import com.brokenfunction.json.decodeJson;
   
   // Trimmed copy of ImprovedHUD IBCore/JSON/JSONSupport.as: decode only.
   public final class JSONSupport
   {
      
      public function JSONSupport()
      {
         super();
         throw new Error("JSONSupport is a static helper.");
      }
      
      public static function decode(input:String) : *
      {
         return decodeJson.decode(input,false);
      }
   }
}

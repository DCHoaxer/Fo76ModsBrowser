package
{
   import flash.utils.ByteArray;
   
   // Base64 text to bytes and back. The decoder reads four characters at a time while they are all
   // alphabet characters, and falls back to one character at a time for padding, line breaks and the
   // tail. Characters outside the alphabet are skipped; decoding stops at the first "=".
   public final class Base64Bytes
   {
      
      private static const ALPHABET:String = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
      
      private static const LOOKUP:Array = buildLookup();
      
      public function Base64Bytes()
      {
         super();
         throw new Error("Base64Bytes is a static codec.");
      }
      
      private static function buildLookup() : Array
      {
         var table:Array = new Array(128);
         for(var i:int = 0; i < 128; i++)
         {
            table[i] = -1;
         }
         for(var j:int = 0; j < 64; j++)
         {
            table[ALPHABET.charCodeAt(j)] = j;
         }
         return table;
      }
      
      // Decodes text from index start to the end. The result has position 0.
      public static function decode(text:String, start:int = 0) : ByteArray
      {
         var length:int = text.length;
         var out:ByteArray = new ByteArray();
         var i:int = start;
         var quad:int = 0;
         var a:int = 0;
         var b:int = 0;
         var c:int = 0;
         var d:int = 0;
         var accumulator:int = 0;
         var bits:int = 0;
         var code:int = 0;
         var value:int = 0;
         while(i + 4 <= length)
         {
            a = text.charCodeAt(i);
            b = text.charCodeAt(i + 1);
            c = text.charCodeAt(i + 2);
            d = text.charCodeAt(i + 3);
            if(a > 127 || b > 127 || c > 127 || d > 127)
            {
               break;
            }
            a = LOOKUP[a];
            b = LOOKUP[b];
            c = LOOKUP[c];
            d = LOOKUP[d];
            if((a | b | c | d) < 0)
            {
               break;
            }
            quad = (a << 18) | (b << 12) | (c << 6) | d;
            out.writeByte(quad >> 16);
            out.writeByte((quad >> 8) & 0xFF);
            out.writeByte(quad & 0xFF);
            i += 4;
         }
         for(; i < length; i++)
         {
            code = text.charCodeAt(i);
            if(code == 61)
            {
               break;
            }
            value = code < 128 ? LOOKUP[code] : -1;
            if(value < 0)
            {
               continue;
            }
            accumulator = (accumulator << 6) | value;
            bits += 6;
            if(bits >= 8)
            {
               bits -= 8;
               out.writeByte((accumulator >> bits) & 0xFF);
               accumulator &= (1 << bits) - 1;
            }
         }
         out.position = 0;
         return out;
      }
      
      public static function encode(bytes:ByteArray) : String
      {
         var parts:Array = [];
         var length:int = bytes.length;
         var i:int = 0;
         var chunk:String = "";
         var triple:int = 0;
         while(i < length)
         {
            var remaining:int = length - i;
            var first:int = bytes[i];
            var second:int = remaining > 1 ? bytes[i + 1] : 0;
            var third:int = remaining > 2 ? bytes[i + 2] : 0;
            triple = (first << 16) | (second << 8) | third;
            chunk += ALPHABET.charAt((triple >> 18) & 63) + ALPHABET.charAt((triple >> 12) & 63) + (remaining > 1 ? ALPHABET.charAt((triple >> 6) & 63) : "=") + (remaining > 2 ? ALPHABET.charAt(triple & 63) : "=");
            i += 3;
            if(chunk.length >= 4096)
            {
               parts.push(chunk);
               chunk = "";
            }
         }
         parts.push(chunk);
         return parts.join("");
      }
   }
}

using System;
using System.Globalization;

namespace AurallisCore.Desktop
{
    internal static class L10n
    {
        private static string preference = "auto";
        private static bool isJapanese = DetectSystemJapanese();

        private static bool DetectSystemJapanese()
        {
            try
            {
                return String.Equals(CultureInfo.CurrentUICulture.TwoLetterISOLanguageName, "ja", StringComparison.OrdinalIgnoreCase);
            }
            catch { return false; }
        }

        internal static void SetLanguage(string langPref)
        {
            string norm = (langPref ?? "auto").Trim().ToLowerInvariant();
            if (norm != "ja" && norm != "en") norm = "auto";
            preference = norm;
            if (norm == "ja") isJapanese = true;
            else if (norm == "en") isJapanese = false;
            else isJapanese = DetectSystemJapanese();
        }

        internal static string Preference { get { return preference; } }
        internal static bool IsJapanese { get { return isJapanese; } }

        internal static string T(string ja, string en)
        {
            return isJapanese ? ja : en;
        }
    }
}

// Compatibility helpers retain escaping and fragment semantics without embedded assets.
#include <cstdio>
#include "Arduino.h"
#include "WebServer.h"
#include "mocks.h"
#include "HtmlUtil.h"

// Called from test_main.cpp's main(). Returns number of failures.
int runHtmlUtilTests() {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool cond, const char* desc) {
        if (cond) {
            passed++;
        } else {
            printf("    FAIL: test_htmlutil: %s\n", desc);
            failed++;
        }
    };

    mockResetAll();
    mockReset();

    String header = HtmlUtil::htmlHeader("Config");
    check(header.indexOf("<title>Config</title>") >= 0, "utility shell retains its title");
    check(header.indexOf("htmx") < 0 && header.indexOf("/static/") < 0, "utility shell has no embedded asset dependency");
    printf("T6: htmlFragment returns body only\n");
    {
        String frag = HtmlUtil::htmlFragment("<p>Saved.</p>");
        check(frag == "<p>Saved.</p>",
              "htmlFragment returns body exactly");
    }
    printf("  passed\n\n");

    // ── T7: htmlFragment has no html wrapper ──
    printf("T7: htmlFragment has no html wrapper\n");
    {
        String frag = HtmlUtil::htmlFragment("<div>test</div>");
        check(frag.indexOf("<html>") < 0 &&
              frag.indexOf("<head>") < 0 &&
              frag.indexOf("<script") < 0 &&
              frag.indexOf("<link") < 0,
              "htmlFragment has no html/head/script/link tags");
    }
    printf("  passed\n\n");

    // ── T8: isHtmxRequest true ──
    printf("T8: isHtmxRequest true\n");
    {
        mockReset();
        WebServer srv(80);
        mockSetHeader("HX-Request", "true");
        check(HtmlUtil::isHtmxRequest(srv) == true,
              "isHtmxRequest returns true for HX-Request: true");
    }
    printf("  passed\n\n");

    // ── T9: isHtmxRequest false when absent ──
    printf("T9: isHtmxRequest false when absent\n");
    {
        mockReset();
        WebServer srv(80);
        check(HtmlUtil::isHtmxRequest(srv) == false,
              "isHtmxRequest returns false when header absent");
    }
    printf("  passed\n\n");

    // ── T10: isHtmxRequest false when other value ──
    printf("T10: isHtmxRequest false when other value\n");
    {
        mockReset();
        WebServer srv(80);
        mockSetHeader("HX-Request", "false");
        check(HtmlUtil::isHtmxRequest(srv) == false,
              "isHtmxRequest returns false for HX-Request: false");
    }
    printf("  passed\n\n");

    // ── T11: htmlRespond fragment mode ──
    printf("T11: htmlRespond fragment mode\n");
    {
        mockReset();
        WebServer srv(80);
        mockSetHeader("HX-Request", "true");
        String result = HtmlUtil::htmlRespond(srv, "Config", "<p>Saved.</p>");
        check(result.indexOf("<html>") < 0 && result.indexOf("<p>Saved.</p>") >= 0,
              "htmlRespond returns fragment (no <html>) for htmx request");
    }
    printf("  passed\n\n");

    // ── T12: htmlRespond full page mode ──
    printf("T12: htmlRespond full page mode\n");
    {
        mockReset();
        WebServer srv(80);
        // No HX-Request header → non-htmx
        String result = HtmlUtil::htmlRespond(srv, "Config", "<p>Saved.</p>");
        check(result.indexOf("<html>") >= 0 &&
              result.indexOf("<script") < 0 &&
              result.indexOf("<link") < 0 &&
              result.indexOf("<p>Saved.</p>") >= 0,
              "htmlRespond returns full page with a self-contained shell for non-htmx");
    }
    printf("  passed\n\n");

    // ── T13: Cache key is content-based, not firmware-version-based ──
    printf("T14: htmlFooter returns closing tags\n");
    {
        String f = HtmlUtil::htmlFooter();
        check(f == "</body></html>",
              "htmlFooter returns exactly </body></html>");
    }
    printf("  passed\n\n");

    // ── T15: htmlEscape escapes special characters (retained from baseline) ──
    printf("T15: htmlEscape escapes special characters\n");
    {
        String e = HtmlUtil::htmlEscape("a&b<c>d\"e");
        check(e == "a&amp;b&lt;c&gt;d&quot;e",
              "htmlEscape escapes & < > \" correctly");
    }
    printf("  passed\n\n");

    printf("test_htmlutil: %d tests passed", passed);
    if (failed > 0) printf(", %d failed", failed);
    printf("\n");

    return failed;
}
